/**************************************************************************
 * Copyright 2009-2015 Olivier Belanger                                   *
 *                                                                        *
 * This file is part of pyo, a python module to help digital signal       *
 * processing script creation.                                            *
 *                                                                        *
 * pyo is free software: you can redistribute it and/or modify            *
 * it under the terms of the GNU Lesser General Public License as         *
 * published by the Free Software Foundation, either version 3 of the     *
 * License, or (at your option) any later version.                        *
 *                                                                        *
 * pyo is distributed in the hope that it will be useful,                 *
 * but WITHOUT ANY WARRANTY; without even the implied warranty of         *
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the          *
 * GNU Lesser General Public License for more details.                    *
 *                                                                        *
 * You should have received a copy of the GNU Lesser General Public       *
 * License along with pyo.  If not, see <http://www.gnu.org/licenses/>.   *
 *************************************************************************/

#include <Python.h>

#include "structmember.h"
#include <math.h>
#include <errno.h>
#include <stdlib.h>

#include "pyomodule.h"
#include "streammodule.h"
#include "servermodule.h"
#include "dummymodule.h"
#include "asigmodule.h"

#define EXPR_NODE_CAPACITY 2048

// arithmetic operators
#define OP_ADD 0
#define OP_SUB 1
#define OP_MUL 2
#define OP_DIV 3
#define OP_EXP 4
#define OP_MOD 5
#define OP_NEG 6

// moving phase operators
#define OP_INC 7
#define OP_DEC 8
#define OP_PHS 9

// trigonometric functions
#define OP_SIN 10
#define OP_COS 11
#define OP_TAN 12
#define OP_TANH 13
#define OP_ATAN 14
#define OP_ATAN2 15

// conditional operators
#define OP_LT 40
#define OP_LE 41
#define OP_GT 42
#define OP_GE 43
#define OP_EQ 44
#define OP_NE 45
#define OP_IF 46
#define OP_AND 47
#define OP_OR 48

// power and logarithmic functions
#define OP_SQRT 50
#define OP_LOG 51
#define OP_LOG2 52
#define OP_LOG10 53
#define OP_POW 54
#define OP_FABS 55
#define OP_FLOOR 56
#define OP_CEIL 57
#define OP_EEXP 58
#define OP_ROUND 59
#define OP_MIN 60
#define OP_MAX 61
#define OP_WRAP 62

// filters
#define OP_RPOLE 70
#define OP_RZERO 71
#define OP_DELAY 72
#define OP_CPOLE 73
#define OP_CZERO 74

// random functions
#define OP_RANDF 80
#define OP_RANDI 81

// sample-and-hold functions
#define OP_SAH 90

// math constants
#define OP_CONST 99
#define OP_PI 100
#define OP_TWOPI 101
#define OP_E 102
#define OP_SR 103

// complex number
#define OP_COMPLEX 120
#define OP_REAL 121
#define OP_IMAG 122

// multi-output
#define OP_OUT 200

typedef struct t_expr
{
    int type_op;
    int num;
    int *nodes;
    int *vars;
    int *input;
    int *inchnls;
    int *output;
    int *outchnls;
    MYFLT *values;
    MYFLT *previous;
    MYFLT result;
    MYFLT result2;
} expr;

/* Translate native infrastructure failures into binding exceptions. */
static int host_error(asig_status status)
{
    if (status == ASIG_OK)
    {
        return 0;
    }

    if (status == ASIG_OUT_OF_MEMORY)
    {
        PyErr_NoMemory();
    }
    else
    {
        PyErr_SetString(PyExc_ValueError, "Invalid interpreter dimensions, channel or stream connection.");
    }

    return -1;
}

/* Python evaluator/sequencer with native scheduling and stable component storage. */
typedef struct
{
    PyObject_HEAD
    PyObject *server;
    Stream *stream;
    asig_multi_output dsp;
    PyObject *input;
    AsigParameter *input_refs;
    Py_ssize_t input_count;
    PyObject *variables;
    int count;
    int chnls;
    MYFLT one_over_sr;
    MYFLT *input_buffer;
    MYFLT *output_buffer;
    expr lexp[EXPR_NODE_CAPACITY];
} Exprer;

void
clearexpr(expr ex)
{
    if (ex.nodes) { PyMem_RawFree(ex.nodes); }

    if (ex.vars) { PyMem_RawFree(ex.vars); }

    if (ex.input) { PyMem_RawFree(ex.input); }

    if (ex.inchnls) { PyMem_RawFree(ex.inchnls); }

    if (ex.output) { PyMem_RawFree(ex.output); }

    if (ex.outchnls) { PyMem_RawFree(ex.outchnls); }

    if (ex.values) { PyMem_RawFree(ex.values); }

    if (ex.previous) { PyMem_RawFree(ex.previous); }
}

expr
initexpr(const char *op, int size)
{
    expr ex;
    int i, value = -1, num = 0;

    if      (strcmp(op, "+") == 0) { value = OP_ADD; num = 2; }
    else if (strcmp(op, "-") == 0) { value = OP_SUB; num = 2; }
    else if (strcmp(op, "*") == 0) {value = OP_MUL; num = 2; }
    else if (strcmp(op, "/") == 0) {value = OP_DIV; num = 2; }
    else if (strcmp(op, "^") == 0) {value = OP_EXP; num = 2; }
    else if (strcmp(op, "%") == 0) {value = OP_MOD; num = 2; }
    else if (strcmp(op, "neg") == 0) {value = OP_NEG; num = 1; }
    else if (strcmp(op, "++") == 0) {value = OP_INC; num = 2; }
    else if (strcmp(op, "--") == 0) {value = OP_DEC; num = 2; }
    else if (strcmp(op, "~") == 0) {value = OP_PHS; num = 2; }
    else if (strcmp(op, "sin") == 0) {value = OP_SIN; num = 1; }
    else if (strcmp(op, "cos") == 0) {value = OP_COS; num = 1; }
    else if (strcmp(op, "tan") == 0) {value = OP_TAN; num = 1; }
    else if (strcmp(op, "tanh") == 0) {value = OP_TANH; num = 1; }
    else if (strcmp(op, "atan") == 0) {value = OP_ATAN; num = 1; }
    else if (strcmp(op, "atan2") == 0) {value = OP_ATAN2; num = 2; }
    else if (strcmp(op, "<") == 0) {value = OP_LT; num = 2; }
    else if (strcmp(op, "<=") == 0) {value = OP_LE; num = 2; }
    else if (strcmp(op, ">") == 0) {value = OP_GT; num = 2; }
    else if (strcmp(op, ">=") == 0) {value = OP_GE; num = 2; }
    else if (strcmp(op, "==") == 0) {value = OP_EQ; num = 2; }
    else if (strcmp(op, "!=") == 0) {value = OP_NE; num = 2; }
    else if (strcmp(op, "if") == 0) {value = OP_IF; num = 3; }
    else if (strcmp(op, "and") == 0) {value = OP_AND; num = 2; }
    else if (strcmp(op, "or") == 0) {value = OP_OR; num = 2; }
    else if (strcmp(op, "sqrt") == 0) {value = OP_SQRT; num = 1; }
    else if (strcmp(op, "log") == 0) {value = OP_LOG; num = 1; }
    else if (strcmp(op, "log2") == 0) {value = OP_LOG2; num = 1; }
    else if (strcmp(op, "log10") == 0) {value = OP_LOG10; num = 1; }
    else if (strcmp(op, "pow") == 0) {value = OP_POW; num = 2; }
    else if (strcmp(op, "abs") == 0) {value = OP_FABS; num = 1; }
    else if (strcmp(op, "floor") == 0) {value = OP_FLOOR; num = 1; }
    else if (strcmp(op, "ceil") == 0) {value = OP_CEIL; num = 1; }
    else if (strcmp(op, "exp") == 0) {value = OP_EEXP; num = 1; }
    else if (strcmp(op, "round") == 0) {value = OP_ROUND; num = 1; }
    else if (strcmp(op, "min") == 0) {value = OP_MIN; num = 2; }
    else if (strcmp(op, "max") == 0) {value = OP_MAX; num = 2; }
    else if (strcmp(op, "wrap") == 0) {value = OP_WRAP; num = 1; }
    else if (strcmp(op, "randf") == 0) {value = OP_RANDF; num = 2; }
    else if (strcmp(op, "randi") == 0) {value = OP_RANDI; num = 2; }
    else if (strcmp(op, "sah") == 0) {value = OP_SAH; num = 2; } // stream, trigger
    else if (strcmp(op, "rpole") == 0) {value = OP_RPOLE; num = 2; }
    else if (strcmp(op, "rzero") == 0) {value = OP_RZERO; num = 2; }
    else if (strcmp(op, "delay") == 0) {value = OP_DELAY; num = 1; }
    else if (strcmp(op, "cpole") == 0) {value = OP_CPOLE; num = 2; }
    else if (strcmp(op, "czero") == 0) {value = OP_CZERO; num = 2; }

    else if (strcmp(op, "complex") == 0) {value = OP_COMPLEX; num = 2; }
    else if (strcmp(op, "real") == 0) {value = OP_REAL; num = 1; }
    else if (strcmp(op, "imag") == 0) {value = OP_IMAG; num = 1; }

    else if (strcmp(op, "out") == 0) {value = OP_OUT; num = 2; }

    else if (strcmp(op, "const") == 0) {value = OP_CONST; num = 1; }
    else if (strcmp(op, "pi") == 0) {value = OP_PI; num = 0; }
    else if (strcmp(op, "twopi") == 0) {value = OP_TWOPI; num = 0; }
    else if (strcmp(op, "e") == 0) {value = OP_E; num = 0; }
    else if (strcmp(op, "sr") == 0) {value = OP_SR; num = 0; }
    else if (size == 1) {value = OP_CONST; num = 1; }

    ex.type_op = value;
    ex.num = num;
    // Allocate an additional space for constant in order to handle complex numbers.
    if (value == OP_CONST)
        num = 2;
    ex.nodes = (int *)PyMem_RawMalloc(num * sizeof(int));
    ex.vars = (int *)PyMem_RawMalloc(num * sizeof(int));
    ex.input = (int *)PyMem_RawMalloc(num * sizeof(int));
    ex.inchnls = (int *)PyMem_RawMalloc(num * sizeof(int));
    ex.output = (int *)PyMem_RawMalloc(num * sizeof(int));
    ex.outchnls = (int *)PyMem_RawMalloc(num * sizeof(int));
    ex.values = (MYFLT *)PyMem_RawMalloc(num * sizeof(MYFLT));
    ex.previous = (MYFLT *)PyMem_RawMalloc(num * sizeof(MYFLT));

    for (i = 0; i < num; i++)
    {
        ex.nodes[i] = ex.vars[i] = ex.inchnls[i] = ex.outchnls[i] = -1;
        ex.input[i] = ex.output[i] = 1;
        ex.values[i] = ex.previous[i] = 0.0;
    }

    ex.result = 0.0;
    ex.result2 = 0.0;
    return ex;
}

void
print_expr(expr ex, int node)
{
    int i;
    PySys_WriteStdout("=== Node # %d ===\n", node);
    PySys_WriteStdout("Operator: %d\nNodes: ", ex.type_op);

    for (i = 0; i < ex.num; i++) { PySys_WriteStdout("%d, ", ex.nodes[i]); }

    PySys_WriteStdout("\nVars: ");

    for (i = 0; i < ex.num; i++) { PySys_WriteStdout("%d, ", ex.vars[i]); }

    PySys_WriteStdout("\nInputs: ");

    for (i = 0; i < ex.num; i++) { PySys_WriteStdout("%d, ", ex.input[i]); }

    PySys_WriteStdout("\nInput channels: ");

    for (i = 0; i < ex.num; i++) { PySys_WriteStdout("%d, ", ex.inchnls[i]); }

    PySys_WriteStdout("\nOutputs: ");

    for (i = 0; i < ex.num; i++) { PySys_WriteStdout("%d, ", ex.output[i]); }

    PySys_WriteStdout("\nOutput channels: ");

    for (i = 0; i < ex.num; i++) { PySys_WriteStdout("%d, ", ex.outchnls[i]); }

    PySys_WriteStdout("\nValues: ");

    for (i = 0; i < ex.num; i++) { PySys_WriteStdout("%f, ", ex.values[i]); }

    PySys_WriteStdout("\n\n");
}

static void
Exprer_process(Exprer *self)
{
    int i, j, k, l, pos = 0, chnl = 0, outpos = 0;
    MYFLT tmp = 0.0, result = 0.0;
    MYFLT nextre = 0.0, lastre = 0.0, nextim = 0.0, lastim = 0.0, coefre = 0.0, coefim = 0.0;
    const MYFLT *in;

    int inputsize = (int)self->input_count;

    if (self->count == 0)
    {
        return;
    }
    else
    {
        for (i = 0; i < self->dsp.bufsize; i++)
        {
            for (l = 0; l < inputsize; l++)
            {
                in = self->input_refs[l].stream->core->data;
                self->input_buffer[l * self->dsp.bufsize + i] = in[i];
            }

            for (j = 0; j < self->count; j++)
            {
                for (k = 0; k < self->lexp[j].num; k++)
                {
                    if (self->lexp[j].nodes[k] != -1)
                    {
                        self->lexp[j].values[k] = self->lexp[self->lexp[j].nodes[k]].result;

                        // in case let statement try to store a complex number, we save the imag part.
                        if (k == 0 &&
                            self->lexp[j].type_op == OP_CONST &&
                            (self->lexp[self->lexp[j].nodes[k]].type_op == OP_CPOLE ||
                             self->lexp[self->lexp[j].nodes[k]].type_op == OP_CZERO ||
                             self->lexp[self->lexp[j].nodes[k]].type_op == OP_COMPLEX ||
                             (
                             self->lexp[self->lexp[j].nodes[k]].type_op == OP_CONST &&
                             self->lexp[self->lexp[j].nodes[k]].num == 2
                             ))
                        )
                        {
                            self->lexp[j].values[k + 1] = self->lexp[self->lexp[j].nodes[k]].result2;
                            self->lexp[j].num = 2;
                        }
                    }
                    else if (self->lexp[j].vars[k] != -1)
                    {
                        self->lexp[j].values[k] = self->lexp[self->lexp[j].vars[k]].result;

                        // in case var statement try to store a complex number, we save the imag part.
                        if (k == 0 &&
                            self->lexp[j].type_op == OP_CONST &&
                            (self->lexp[self->lexp[j].vars[k]].type_op == OP_CPOLE ||
                             self->lexp[self->lexp[j].vars[k]].type_op == OP_CZERO ||
                             self->lexp[self->lexp[j].vars[k]].type_op == OP_COMPLEX))
                        {
                            self->lexp[j].values[k + 1] = self->lexp[self->lexp[j].vars[k]].result2;
                            self->lexp[j].num = 2;
                        }
                    }
                    else if (self->lexp[j].input[k] < 1)
                    {
                        chnl = self->lexp[j].inchnls[k];
                        pos = i + self->lexp[j].input[k];

                        if (pos < 0)
                            pos += self->dsp.bufsize;

                        self->lexp[j].values[k] = self->input_buffer[chnl * self->dsp.bufsize + pos];
                    }
                    else if (self->lexp[j].output[k] < 0)
                    {
                        chnl = self->lexp[j].outchnls[k];
                        pos = i + self->lexp[j].output[k];

                        if (pos < 0)
                            pos += self->dsp.bufsize;

                        self->lexp[j].values[k] = self->output_buffer[chnl * self->dsp.bufsize + pos];
                    }
                }

                switch (self->lexp[j].type_op)
                {
                    case OP_ADD:
                        self->lexp[j].result = self->lexp[j].values[0] + self->lexp[j].values[1];
                        break;

                    case OP_SUB:
                        self->lexp[j].result = self->lexp[j].values[0] - self->lexp[j].values[1];
                        break;

                    case OP_MUL:
                        self->lexp[j].result = self->lexp[j].values[0] * self->lexp[j].values[1];
                        break;

                    case OP_DIV:
                        self->lexp[j].result = self->lexp[j].values[0] / self->lexp[j].values[1];
                        break;

                    case OP_EXP:
                        self->lexp[j].result = MYPOW(self->lexp[j].values[0], self->lexp[j].values[1]);
                        break;

                    case OP_MOD:
                        self->lexp[j].result = MYFMOD(self->lexp[j].values[0], self->lexp[j].values[1]);
                        break;

                    case OP_NEG:
                        self->lexp[j].result = -self->lexp[j].values[0];
                        break;

                    case OP_INC:
                        self->lexp[j].result = self->lexp[j].previous[0];
                        self->lexp[j].previous[0] = MYFMOD(self->lexp[j].previous[0] + self->lexp[j].values[0], self->lexp[j].values[1]);
                        break;

                    case OP_DEC:
                        self->lexp[j].result -= self->lexp[j].values[0];

                        if (self->lexp[j].result < 0) { self->lexp[j].result += self->lexp[j].values[1]; }

                        break;

                    case OP_PHS:
                        tmp = self->lexp[j].previous[0] + self->lexp[j].values[1];

                        if (tmp >= 1) { tmp -= 1.0; }

                        self->lexp[j].result = tmp;
                        self->lexp[j].previous[0] += (self->lexp[j].values[0] * self->one_over_sr);

                        if (self->lexp[j].previous[0] >= 1) { self->lexp[j].previous[0] -= 1.0; }

                        break;

                    case OP_SIN:
                        self->lexp[j].result = MYSIN(self->lexp[j].values[0]);
                        break;

                    case OP_COS:
                        self->lexp[j].result = MYCOS(self->lexp[j].values[0]);
                        break;

                    case OP_TAN:
                        self->lexp[j].result = MYTAN(self->lexp[j].values[0]);
                        break;

                    case OP_TANH:
                        self->lexp[j].result = MYTANH(self->lexp[j].values[0]);
                        break;

                    case OP_ATAN:
                        self->lexp[j].result = MYATAN(self->lexp[j].values[0]);
                        break;

                    case OP_ATAN2:
                        self->lexp[j].result = MYATAN2(self->lexp[j].values[0], self->lexp[j].values[1]);
                        break;

                    case OP_LT:
                        self->lexp[j].result = self->lexp[j].values[0] < self->lexp[j].values[1] ? 1.0 : 0.0;
                        break;

                    case OP_LE:
                        self->lexp[j].result = self->lexp[j].values[0] <= self->lexp[j].values[1] ? 1.0 : 0.0;
                        break;

                    case OP_GT:
                        self->lexp[j].result = self->lexp[j].values[0] > self->lexp[j].values[1] ? 1.0 : 0.0;
                        break;

                    case OP_GE:
                        self->lexp[j].result = self->lexp[j].values[0] >= self->lexp[j].values[1] ? 1.0 : 0.0;
                        break;

                    case OP_EQ:
                        self->lexp[j].result = self->lexp[j].values[0] == self->lexp[j].values[1] ? 1.0 : 0.0;
                        break;

                    case OP_NE:
                        self->lexp[j].result = self->lexp[j].values[0] != self->lexp[j].values[1] ? 1.0 : 0.0;
                        break;

                    case OP_IF:
                        self->lexp[j].result = self->lexp[j].values[0] != 0 ? self->lexp[j].values[1] : self->lexp[j].values[2];
                        break;

                    case OP_AND:
                        self->lexp[j].result = self->lexp[j].values[0] != 0 && self->lexp[j].values[1] != 0 ? 1.0 : 0.0;
                        break;

                    case OP_OR:
                        self->lexp[j].result = self->lexp[j].values[0] != 0 || self->lexp[j].values[1] != 0 ? 1.0 : 0.0;
                        break;

                    case OP_SQRT:
                        self->lexp[j].result = MYSQRT(self->lexp[j].values[0]);
                        break;

                    case OP_LOG:
                        self->lexp[j].result = MYLOG(self->lexp[j].values[0]);
                        break;

                    case OP_LOG2:
                        self->lexp[j].result = MYLOG2(self->lexp[j].values[0]);
                        break;

                    case OP_LOG10:
                        self->lexp[j].result = MYLOG10(self->lexp[j].values[0]);
                        break;

                    case OP_POW:
                        self->lexp[j].result = MYPOW(self->lexp[j].values[0], self->lexp[j].values[1]);
                        break;

                    case OP_FABS:
                        self->lexp[j].result = MYFABS(self->lexp[j].values[0]);
                        break;

                    case OP_FLOOR:
                        self->lexp[j].result = MYFLOOR(self->lexp[j].values[0]);
                        break;

                    case OP_CEIL:
                        self->lexp[j].result = MYCEIL(self->lexp[j].values[0]);
                        break;

                    case OP_EEXP:
                        self->lexp[j].result = MYEXP(self->lexp[j].values[0]);
                        break;

                    case OP_ROUND:
                        self->lexp[j].result = MYROUND(self->lexp[j].values[0]);
                        break;

                    case OP_MIN:
                        self->lexp[j].result = self->lexp[j].values[0] < self->lexp[j].values[1] ? self->lexp[j].values[0] : self->lexp[j].values[1];
                        break;

                    case OP_MAX:
                        self->lexp[j].result = self->lexp[j].values[0] > self->lexp[j].values[1] ? self->lexp[j].values[0] : self->lexp[j].values[1];
                        break;

                    case OP_WRAP:
                        tmp = self->lexp[j].values[0];

                        while (tmp < 0.0) {tmp += 1.0; }

                        while (tmp >= 1.0) {tmp -= 1.0; }

                        self->lexp[j].result = tmp;
                        break;

                    case OP_RANDF:
                        self->lexp[j].result = RANDOM_UNIFORM * (self->lexp[j].values[1] - self->lexp[j].values[0]) + self->lexp[j].values[0];
                        break;

                    case OP_RANDI:
                        self->lexp[j].result = MYFLOOR(RANDOM_UNIFORM * (self->lexp[j].values[1] - self->lexp[j].values[0]) + self->lexp[j].values[0]);
                        break;

                    case OP_SAH:
                        self->lexp[j].result = self->lexp[j].values[1] < self->lexp[j].previous[1] ? self->lexp[j].values[0] : self->lexp[j].result;
                        self->lexp[j].previous[1] = self->lexp[j].values[1];
                        break;

                    case OP_RPOLE:
                        self->lexp[j].result = self->lexp[j].values[0] + self->lexp[j].result * self->lexp[j].values[1];
                        break;

                    case OP_RZERO:
                        self->lexp[j].result = self->lexp[j].values[0] - self->lexp[j].previous[0] * self->lexp[j].values[1];
                        self->lexp[j].previous[0] = self->lexp[j].values[0];
                        break;

                    case OP_DELAY:
                        self->lexp[j].result = self->lexp[j].previous[0];
                        self->lexp[j].previous[0] = self->lexp[j].values[0];
                        break;

                    case OP_CZERO:
                        if (self->lexp[j].nodes[0] != -1)
                        {
                            nextre = self->lexp[self->lexp[j].nodes[0]].result;
                            nextim = self->lexp[self->lexp[j].nodes[0]].result2;
                        }
                        else
                        {
                            nextre = 0.0;
                            nextim = 0.0;
                        }

                        if (self->lexp[j].nodes[1] != -1)
                        {
                            coefre = self->lexp[self->lexp[j].nodes[1]].result;
                            coefim = self->lexp[self->lexp[j].nodes[1]].result2;
                        }
                        else
                        {
                            coefre = 0.0;
                            coefim = 0.0;
                        }

                        lastre = self->lexp[j].previous[0];
                        lastim = self->lexp[j].previous[1];
                        self->lexp[j].result = nextre - lastre * coefre + lastim * coefim;
                        self->lexp[j].result2 = nextim - lastre * coefim - lastim * coefre;
                        self->lexp[j].previous[0] = nextre;
                        self->lexp[j].previous[1] = nextim;
                        break;

                    case OP_CPOLE:
                        if (self->lexp[j].nodes[0] != -1)
                        {
                            nextre = self->lexp[self->lexp[j].nodes[0]].result;
                            nextim = self->lexp[self->lexp[j].nodes[0]].result2;
                        }
                        else
                        {
                            nextre = 0.0;
                            nextim = 0.0;
                        }

                        if (self->lexp[j].nodes[1] != -1)
                        {
                            coefre = self->lexp[self->lexp[j].nodes[1]].result;
                            coefim = self->lexp[self->lexp[j].nodes[1]].result2;
                        }
                        else
                        {
                            coefre = 0.0;
                            coefim = 0.0;
                        }

                        lastre = self->lexp[j].previous[0];
                        lastim = self->lexp[j].previous[1];
                        tmp = self->lexp[j].result = nextre + lastre * coefre - lastim * coefim;
                        self->lexp[j].previous[1] = self->lexp[j].result2 = nextim + lastre * coefim + lastim * coefre;
                        self->lexp[j].previous[0] = tmp;
                        break;

                    case OP_COMPLEX:
                        self->lexp[j].result = self->lexp[j].values[0];
                        self->lexp[j].result2 = self->lexp[j].values[1];
                        break;

                    case OP_REAL:
                        if (self->lexp[j].nodes[0] != -1)
                        {
                            self->lexp[j].result = self->lexp[self->lexp[j].nodes[0]].result;
                        }
                        else if (self->lexp[j].vars[0] != -1)
                        {
                            self->lexp[j].result = self->lexp[self->lexp[j].vars[0]].result;
                        }
                        else
                        {
                            self->lexp[j].result = self->lexp[j].result;
                        }

                        break;

                    case OP_IMAG:
                        if (self->lexp[j].nodes[0] != -1)
                        {
                            self->lexp[j].result = self->lexp[self->lexp[j].nodes[0]].result2;
                        }
                        else if (self->lexp[j].vars[0] != -1)
                        {
                            self->lexp[j].result = self->lexp[self->lexp[j].vars[0]].result2;
                        }
                        else
                        {
                            self->lexp[j].result = self->lexp[j].result2;
                        }

                        break;

                    case OP_CONST:
                        self->lexp[j].result = self->lexp[j].values[0];
                        // in case let (which becomes a const) statement try to store a complex number, we save the imag part.
                        self->lexp[j].result2 = self->lexp[j].values[1];
                        break;

                    case OP_PI:
                        self->lexp[j].result = PI;
                        break;

                    case OP_TWOPI:
                        self->lexp[j].result = TWOPI;
                        break;

                    case OP_E:
                        self->lexp[j].result = E;
                        break;

                    case OP_SR:
                        self->lexp[j].result = self->dsp.sr;
                        break;

                    case OP_OUT:
                        if (!isfinite(self->lexp[j].values[0]) ||
                                self->lexp[j].values[0] < 0.0 ||
                                self->lexp[j].values[0] >= self->chnls)
                        {
                            outpos = i;
                        }
                        else
                        {
                            outpos = (int)self->lexp[j].values[0] * self->dsp.bufsize + i;
                        }

                        self->output_buffer[outpos] = self->lexp[j].values[1];
                        break;
                }

                result = self->lexp[j].result;
            }

            if (self->chnls == 1)
            {
                self->output_buffer[i] = result;
            }
        }
    }
}



static void Exprer_compute_next_data_frame(Exprer *self)
{
    Exprer_process(self);
}

/* Detach scheduling before freeing interpreter-owned resources. */
static int Exprer_traverse(Exprer *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->input);
    Py_VISIT(self->variables);
    for (Py_ssize_t i = 0; i < self->input_count; i++)
    {
        Py_VISIT(self->input_refs[i].object);
        Py_VISIT(self->input_refs[i].stream);
    }

    return 0;
}

static int Exprer_clear(Exprer *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    for (int i = 0; i < self->count; i++)
    {
        clearexpr(self->lexp[i]);
        memset(&self->lexp[i], 0, sizeof(self->lexp[i]));
    }

    self->count = 0;
    AsigParameter *previous = self->input_refs;
    Py_ssize_t count = self->input_count;
    self->input_refs = NULL;
    self->input_count = 0;
    PyMem_Free(self->input_buffer);
    self->input_buffer = NULL;
    self->output_buffer = NULL;
    asig_multi_output_destroy(&self->dsp);
    for (Py_ssize_t i = 0; i < count; i++)
    {
        Asig_ClearParameter(&previous[i]);
    }

    PyMem_Free(previous);
    Py_CLEAR(self->input);
    Py_CLEAR(self->variables);
    Py_CLEAR(self->server);

    return 0;
}

static void Exprer_dealloc(Exprer *self)
{
    pyo_GC_UNTRACK(self);
    Exprer_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Exprer_getServer(Exprer *self)
{
    GET_SERVER
}

static PyObject * Exprer_getStream(Exprer *self)
{
    GET_STREAM
}

static PyObject * Exprer_play(Exprer *self, PyObject *args, PyObject *kwds)
{
    return Asig_PlayStream(
        (PyObject *)self,
        self->server,
        &self->dsp.stream,
        self->dsp.sr,
        self->dsp.bufsize,
        args,
        kwds,
        0
    );
}

static PyObject * Exprer_stop(Exprer *self, PyObject *args, PyObject *kwds)
{

    return Asig_StopStream(&self->dsp.stream, self->dsp.sr, self->dsp.bufsize, args, kwds);
}



/* Prepare and atomically replace a same-width input bank outside evaluation. */
static PyObject * Exprer_setInput(Exprer *self, PyObject *arg)
{
    if (!self->dsp.samples)
    {
        PyErr_SetString(PyExc_RuntimeError, "Cannot edit a detached Expr producer.");
        return NULL;
    }

    PyObject *snapshot = PySequence_List(arg);
    if (!snapshot)
    {
        return NULL;
    }

    Py_ssize_t count = PyList_GET_SIZE(snapshot);
    if (count != self->input_count)
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError, "Expr replacement input must preserve the compiled channel count.");
        return NULL;
    }

    AsigParameter *next = PyMem_Calloc((size_t)count, sizeof(*next));
    if (!next)
    {
        Py_DECREF(snapshot);
        return PyErr_NoMemory();
    }

    for (Py_ssize_t i = 0; i < count; i++)
    {
        PyObject *provider = PyList_GET_ITEM(snapshot, i);
        next[i].stream = Asig_GetStream(provider, self->dsp.bufsize);
        if (!next[i].stream)
        {
            for (Py_ssize_t j = 0; j < count; j++)
            {
                Asig_ClearParameter(&next[j]);
            }

            PyMem_Free(next);
            Py_DECREF(snapshot);
            return NULL;
        }

        next[i].object = Py_NewRef(provider);
    }

    AsigParameter *previous = self->input_refs;
    PyObject *old_input = self->input;
    self->input_refs = next;
    self->input = snapshot;
    for (Py_ssize_t i = 0; i < count; i++)
    {
        Asig_ClearParameter(&previous[i]);
    }

    PyMem_Free(previous);
    Py_DECREF(old_input);
    Py_RETURN_NONE;
}

static PyObject * Exprer_get_input(Exprer *self, void *closure)
{
    (void)closure;

    return self->input ? PyList_GetSlice(self->input, 0, self->input_count) : Py_NewRef(Py_None);
}

static int Exprer_set_input(Exprer *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete Expr input.");
        return -1;
    }

    PyObject *result = Exprer_setInput(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Exprer_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *input, *expression = NULL;
    int channels = 1;
    MYFLT initial = 0;
    /* Existing interpreter constructor keyword order. */
    static char *keywords[] = {"input", "expr", "outs", "initout", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, TYPE_O_OIF, keywords, &input, &expression, &channels, &initial))
    {
        return NULL;
    }

    if (channels < 1)
    {
        channels = 1;
    }

    PyObject *snapshot = PySequence_List(input);
    if (!snapshot)
    {
        return NULL;
    }

    Py_ssize_t count = PyList_GET_SIZE(snapshot);
    if (count < 1 || count > INT_MAX)
    {
        Py_DECREF(snapshot);
        PyErr_SetString(PyExc_ValueError, "Expr requires a nonempty input source list.");
        return NULL;
    }

    Exprer *self = (Exprer *)type->tp_alloc(type, 0);
    if (!self)
    {
        Py_DECREF(snapshot);
        return NULL;
    }

    self->input = snapshot;
    self->chnls = channels;
    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    int frames = asig_server_get_buffer_size(server);
    if (frames < 1 || channels > INT_MAX / frames || count > INT_MAX / frames ||
        (size_t)count > SIZE_MAX / ((size_t)frames * sizeof(MYFLT)))
    {
        PyErr_SetString(PyExc_ValueError, "Expr dimensions are not representable.");
        Py_DECREF(self);
        return NULL;
    }

    if (host_error(
        asig_multi_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            frames,
            (size_t)channels,
            NULL,
            NULL,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->variables = PyDict_New();
    self->input_refs = PyMem_Calloc((size_t)count, sizeof(*self->input_refs));
    self->input_buffer = PyMem_Calloc((size_t)count * frames, sizeof(MYFLT));
    if (!self->variables || !self->input_refs || !self->input_buffer)
    {
        PyErr_NoMemory();
        Py_DECREF(self);
        return NULL;
    }

    self->input_count = count;
    for (Py_ssize_t i = 0; i < count; i++)
    {
        PyObject *provider = PyList_GET_ITEM(snapshot, i);
        Stream *stream = Asig_GetStream(provider, frames);
        if (!stream)
        {
            Py_DECREF(self);
            return NULL;
        }

        self->input_refs[i].object = Py_NewRef(provider);
        self->input_refs[i].stream = stream;
    }

    self->one_over_sr = 1.0 / self->dsp.sr;
    self->output_buffer = self->dsp.samples;
    for (size_t i = 0; i < (size_t)channels * frames; i++)
    {
        self->output_buffer[i] = initial;
    }

    if (expression)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setExpr", expression);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Exprer_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}


;
;

;
;

static int
Exprer_validateReferences(Exprer *self, PyObject *sentence, Py_ssize_t node_count)
{
    PyObject *open = NULL, *close = NULL, *space = NULL;
    PyObject *without_open = NULL, *without_braces = NULL, *tokens = NULL;
    Py_ssize_t i, input_channels;
    long channel, offset, node;
    int output_channels = self->chnls < 1 ? 1 : self->chnls;
    int result = -1;
    const char *token, *cursor;
    char *end;

    input_channels = PyList_Size(self->input);
    if (input_channels < 0)
        return -1;

    open = PyUnicode_FromString("(");
    close = PyUnicode_FromString(")");
    space = PyUnicode_FromString(" ");
    if (open == NULL || close == NULL || space == NULL)
        goto cleanup;

    without_open = PyUnicode_Replace(sentence, open, space, -1);
    if (without_open == NULL)
        goto cleanup;
    without_braces = PyUnicode_Replace(without_open, close, space, -1);
    if (without_braces == NULL)
        goto cleanup;
    tokens = PyUnicode_Split(without_braces, NULL, -1);
    if (tokens == NULL)
        goto cleanup;

    for (i = 0; i < PyList_Size(tokens); i++)
    {
        token = PyUnicode_AsUTF8(PyList_GetItem(tokens, i));
        if (token == NULL)
            goto cleanup;

        if (token[0] == '_')
        {
            cursor = token + 1;
            errno = 0;
            node = strtol(cursor, &end, 0);
            if (end == cursor || *end != '\0' || errno == ERANGE ||
                    node < 0 || node >= node_count)
                goto invalid_reference;
        }
        else if (strncmp(token, "$x", 2) == 0 || strncmp(token, "$y", 2) == 0)
        {
            cursor = token + 2;
            channel = 0;
            if (*cursor != '[')
            {
                errno = 0;
                channel = strtol(cursor, &end, 0);
                if (end == cursor || errno == ERANGE)
                    goto invalid_reference;
                cursor = end;
            }

            if (*cursor != '[' || channel < 0 ||
                    (token[1] == 'x' && channel >= input_channels) ||
                    (token[1] == 'y' && channel >= output_channels))
                goto invalid_reference;

            cursor++;
            errno = 0;
            offset = strtol(cursor, &end, 0);
            if (end == cursor || errno == ERANGE || *end != ']' || end[1] != '\0' ||
                    offset < -self->dsp.bufsize ||
                    (token[1] == 'x' && offset > 0) ||
                    (token[1] == 'y' && offset >= 0))
                goto invalid_reference;
        }
    }

    result = 0;
    goto cleanup;

invalid_reference:
    PyErr_Format(PyExc_ValueError, "Invalid or out-of-range Expr reference: %s", token);

cleanup:
    Py_XDECREF(open);
    Py_XDECREF(close);
    Py_XDECREF(space);
    Py_XDECREF(without_open);
    Py_XDECREF(without_braces);
    Py_XDECREF(tokens);
    return result;
}

static PyObject *
Exprer_setExpr(Exprer *self, PyObject *arg)
{
    int i, j = 0, count = 0;
    PyObject *sentence = NULL, *explist = NULL, *tmpchnl = NULL, *waitingList = NULL;
    Py_ssize_t len, start, end, chpos = 0;

    if (PyUnicode_Check(arg))
    {
        PyObject *closeToken = PyUnicode_FromString(")");
        if (closeToken == NULL)
            return NULL;

        Py_ssize_t node_count = PyUnicode_Count(arg, closeToken, 0, PyUnicode_GetLength(arg));
        Py_DECREF(closeToken);
        if (node_count < 0)
            return NULL;

        /* Reserve one additional node for the final root expression. */
        if (node_count >= EXPR_NODE_CAPACITY)
        {
            PyErr_Format(PyExc_ValueError, "Expr supports at most %d nodes, including the final root expression.", EXPR_NODE_CAPACITY);
            return NULL;
        }

        if (Exprer_validateReferences(self, arg, node_count + 1) < 0)
            return NULL;

        Py_INCREF(arg);
        Py_XDECREF(sentence);
        sentence = arg;
        len = PyUnicode_GetLength(sentence);

        if (len == 0)
        {
            Py_RETURN_NONE;
        }

        PyDict_Clear(self->variables);
        PyObject *varDict = PyDict_New();
        PyObject *waitingDict = PyDict_New();

        PyObject *braceOpenToken = PyUnicode_FromString("(");
        PyObject *braceCloseToken = PyUnicode_FromString(")");
        PyObject *xargToken = PyUnicode_FromString("$x");
        PyObject *yargToken = PyUnicode_FromString("$y");
        PyObject *constToken = PyUnicode_FromString("const");

        if (PyUnicode_Count(sentence, braceCloseToken, 0, len) != PyUnicode_Count(sentence, braceOpenToken, 0, len))
        {
            PySys_WriteStdout("Expr: mismatched brackets, expression bypassed.\n");
            Py_RETURN_NONE;
        }

        for (i = 0; i < self->count; i++)
        {
            clearexpr(self->lexp[i]);
        }

        self->count = 0;

        while (PyUnicode_Find(sentence, braceCloseToken, 0, len, 1) != -1)
        {
            end = PyUnicode_Find(sentence, braceCloseToken, 0, len, 1) + 1;
            start = PyUnicode_Find(sentence, braceOpenToken, 0, end, -1);
            PyObject *exp = PySequence_GetSlice(sentence, start, end);

            PyObject *let_Token = PyUnicode_FromString("let ");
            PyObject *var_Token = PyUnicode_FromString("var ");
            if (PyUnicode_Contains(exp, let_Token) || PyUnicode_Contains(exp, var_Token))
            {
                PyObject *slice1 = PySequence_GetSlice(sentence, 0, start);
                PyObject *slice2 = PySequence_GetSlice(sentence, end, len);
                PyObject *new_sentence = PyUnicode_Concat(slice1, slice2);
                Py_DECREF(sentence);
                sentence = new_sentence;
                Py_DECREF(slice1);
                Py_DECREF(slice2);
            }
            else
            {
                PyObject *placeHolder = PyUnicode_FromString("_%d");
                PyObject *placeHolderFormat = PyUnicode_Format(placeHolder, PyLong_FromLong(self->count));
                PyObject* new_sentence = PyUnicode_Replace(sentence, exp, placeHolderFormat, 1);
                Py_DECREF(sentence);
                sentence = new_sentence;
                Py_DECREF(placeHolder);
                Py_DECREF(placeHolderFormat);
            }
            Py_DECREF(let_Token);
            Py_DECREF(var_Token);

            PyObject *new_exp = PyUnicode_Replace(exp, braceOpenToken, PyUnicode_FromString(""), -1);
            PyObject *new_exp2 = PyUnicode_Replace(new_exp, braceCloseToken, PyUnicode_FromString(""), -1);
            explist = PyUnicode_Split(new_exp2, NULL, -1);
            Py_DECREF(new_exp);
            Py_DECREF(new_exp2);

            // Prepare variable from "var" function
            PyObject *varToken = PyUnicode_FromString("var");
            if (PyUnicode_Compare(PyList_GetItem(explist, 0), varToken) == 0)
            {
                Py_INCREF(constToken);
                PyList_SetItem(explist, 0, constToken);
                PyDict_SetItem(self->variables, PyList_GetItem(explist, 1), PyLong_FromLong(self->count));
                PySequence_DelItem(explist, 1);
            }
            Py_DECREF(varToken);

            double initval = 0.0;

            // Prepare variable from "let" function
            PyObject *letToken = PyUnicode_FromString("let");
            if (PyUnicode_Compare(PyList_GetItem(explist, 0), letToken) == 0)
            {
                Py_INCREF(constToken);
                PyList_SetItem(explist, 0, constToken);

                if (PyList_Size(explist) == 4)
                {
                    PyObject *valueAsFloat = PyFloat_FromString(PyList_GetItem(explist, 3));
                    initval = PyFloat_AsDouble(valueAsFloat);
                    PySequence_DelItem(explist, 3);
                    Py_DECREF(valueAsFloat);
                }

                if (PyDict_GetItem(waitingDict, PyList_GetItem(explist, 1)) != NULL)
                {
                    waitingList = PyDict_GetItem(waitingDict, PyList_GetItem(explist, 1));

                    for (j = 0; j < PyList_Size(waitingList); j++)
                    {
                        count = PyLong_AsLong(PyTuple_GetItem(PyList_GetItem(waitingList, j), 0));
                        i = PyLong_AsLong(PyTuple_GetItem(PyList_GetItem(waitingList, j), 1));
                        self->lexp[count].vars[i] = self->count;
                    }

                    PyDict_DelItem(waitingDict, PyList_GetItem(explist, 1));
                }

                PyDict_SetItem(varDict, PyList_GetItem(explist, 1), PyLong_FromLong(self->count));
                PySequence_DelItem(explist, 1);
            }
            Py_DECREF(letToken);

            // Initialize expression node
            self->lexp[self->count] = initexpr(PyUnicode_AsUTF8(PyList_GetItem(explist, 0)), PyList_Size(explist));

            if (initval != 0.0)
                self->lexp[self->count].result = initval;

            if (PyList_Size(explist) == 1 && self->lexp[self->count].type_op == OP_CONST)
            {
                PyList_Insert(explist, 0, constToken);
            }

            while (PyList_Size(explist) < (self->lexp[self->count].num + 1))
            {
                PyList_Append(explist, PyUnicode_FromString("0.0"));
            }

            for (i = 0; i < self->lexp[self->count].num; i++)
            {
                if (PyUnicode_Contains(PyList_GetItem(explist, i + 1), PyUnicode_FromString("_")))
                {
                    PyObject *tmpstr = PyUnicode_Replace(PyList_GetItem(explist, i + 1), PyUnicode_FromString("_"), PyUnicode_FromString(""), -1);
                    self->lexp[self->count].nodes[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(tmpstr), NULL, 0));
                    Py_DECREF(tmpstr);
                }
                else if (PyUnicode_Contains(PyList_GetItem(explist, i + 1), PyUnicode_FromString("#")))
                {
                    if (PyDict_GetItem(self->variables, PyList_GetItem(explist, i + 1)) != NULL)
                    {
                        self->lexp[self->count].vars[i] = PyLong_AsLong(PyDict_GetItem(self->variables, PyList_GetItem(explist, i + 1)));
                    }
                    else if (PyDict_GetItem(varDict, PyList_GetItem(explist, i + 1)) != NULL)
                    {
                        self->lexp[self->count].vars[i] = PyLong_AsLong(PyDict_GetItem(varDict, PyList_GetItem(explist, i + 1)));
                    }
                    else
                    {
                        if (PyDict_GetItem(waitingDict, PyList_GetItem(explist, i + 1)) == NULL)
                            waitingList = PyList_New(0);
                        else
                            waitingList = PyDict_GetItem(waitingDict, PyList_GetItem(explist, i + 1));

                        PyObject *tmptup = PyTuple_Pack(2, PyLong_FromLong(self->count), PyLong_FromLong(i));
                        PyList_Append(waitingList, tmptup);
                        PyDict_SetItem(waitingDict, PyList_GetItem(explist, i + 1), waitingList);
                        Py_DECREF(tmptup);
                    }
                }
                else if (PyUnicode_Contains(PyList_GetItem(explist, i + 1), xargToken))
                {
                    PyObject *tmpstr = PyUnicode_Replace(PyList_GetItem(explist, i + 1), xargToken, PyUnicode_FromString(""), -1);
                    chpos = PyUnicode_Find(tmpstr, PyUnicode_FromString("["), 0, PyUnicode_GetLength(tmpstr), 1);

                    if (chpos == 0)
                    {
                        self->lexp[self->count].inchnls[i] = 0;
                    }
                    else
                    {
                        self->lexp[self->count].inchnls[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(PyUnicode_Substring(tmpstr, 0, chpos)), NULL, 0));
                        PyObject *substr = PyUnicode_Substring(tmpstr, chpos, PyUnicode_GetLength(tmpstr));
                        Py_DECREF(tmpstr);
                        tmpstr = substr;
                    }

                    PyObject *new_tmpstr = PyUnicode_Replace(tmpstr, PyUnicode_FromString("["), PyUnicode_FromString(""), -1);
                    PyObject *new_tmpstr2 = PyUnicode_Replace(new_tmpstr, PyUnicode_FromString("]"), PyUnicode_FromString(""), -1);
                    self->lexp[self->count].input[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(new_tmpstr2), NULL, 0));
                    Py_DECREF(tmpstr);
                    Py_DECREF(new_tmpstr);
                    Py_DECREF(new_tmpstr2);
                }
                else if (PyUnicode_Contains(PyList_GetItem(explist, i + 1), yargToken))
                {
                    PyObject *tmpstr = PyUnicode_Replace(PyList_GetItem(explist, i + 1), yargToken, PyUnicode_FromString(""), -1);
                    chpos = PyUnicode_Find(tmpstr, PyUnicode_FromString("["), 0, PyUnicode_GetLength(tmpstr), 1);

                    if (chpos == 0)
                    {
                        self->lexp[self->count].outchnls[i] = 0;
                    }
                    else
                    {
                        self->lexp[self->count].outchnls[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(PyUnicode_Substring(tmpstr, 0, chpos)), NULL, 0));
                        PyObject *substr = PyUnicode_Substring(tmpstr, chpos, PyUnicode_GetLength(tmpstr));
                        Py_DECREF(tmpstr);
                        tmpstr = substr;
                    }

                    PyObject *new_tmpstr = PyUnicode_Replace(tmpstr, PyUnicode_FromString("["), PyUnicode_FromString(""), -1);
                    PyObject *new_tmpstr2 = PyUnicode_Replace(new_tmpstr, PyUnicode_FromString("]"), PyUnicode_FromString(""), -1);
                    self->lexp[self->count].output[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(new_tmpstr2), NULL, 0));
                    Py_DECREF(tmpstr);
                    Py_DECREF(new_tmpstr);
                    Py_DECREF(new_tmpstr2);
                }
                else
                {
                    PyObject *valueAsFloat = PyFloat_FromString(PyList_GetItem(explist, i + 1));
                    self->lexp[self->count].values[i] = PyFloat_AsDouble(valueAsFloat);
                    Py_DECREF(valueAsFloat);
                }
            }

            Py_DECREF(exp);

            len = PyUnicode_GetLength(sentence);
            self->count++;
        }

        explist = PyUnicode_Split(sentence, NULL, -1);

        if (PyList_Size(explist) == 1)
            PyList_Insert(explist, 0, constToken);

        // Initialize last expression node
        self->lexp[self->count] = initexpr(PyUnicode_AsUTF8(PyList_GetItem(explist, 0)), PyList_Size(explist));

        for (i = 0; i < self->lexp[self->count].num; i++)
        {
            if (PyUnicode_Contains(PyList_GetItem(explist, i + 1), PyUnicode_FromString("_")))
            {
                PyObject *tmpstr = PyUnicode_Replace(PyList_GetItem(explist, i + 1), PyUnicode_FromString("_"), PyUnicode_FromString(""), -1);
                self->lexp[self->count].nodes[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(tmpstr), NULL, 0));
                Py_DECREF(tmpstr);
            }
            else if (PyUnicode_Contains(PyList_GetItem(explist, i + 1), PyUnicode_FromString("#")))
            {
                self->lexp[self->count].vars[i] = PyLong_AsLong(PyDict_GetItem(varDict, PyList_GetItem(explist, i + 1)));
            }
            else if (PyUnicode_Contains(PyList_GetItem(explist, i + 1), xargToken))
            {
                PyObject *tmpstr = PyUnicode_Replace(PyList_GetItem(explist, i + 1), xargToken, PyUnicode_FromString(""), -1);
                chpos = PyUnicode_Find(tmpstr, PyUnicode_FromString("["), 0, PyUnicode_GetLength(tmpstr), 1);

                if (chpos == 0)
                {
                    self->lexp[self->count].inchnls[i] = 0;
                }
                else
                {
                    self->lexp[self->count].inchnls[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(PyUnicode_Substring(tmpstr, 0, chpos)), NULL, 0));
                    PyObject *substr = PyUnicode_Substring(tmpstr, chpos, PyUnicode_GetLength(tmpstr));
                    Py_DECREF(tmpstr);
                    tmpstr = substr;
                }

                PyObject *new_tmpstr = PyUnicode_Replace(tmpstr, PyUnicode_FromString("["), PyUnicode_FromString(""), -1);
                PyObject *new_tmpstr2 = PyUnicode_Replace(new_tmpstr, PyUnicode_FromString("]"), PyUnicode_FromString(""), -1);
                self->lexp[self->count].input[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(new_tmpstr2), NULL, 0));
                Py_DECREF(tmpstr);
                Py_DECREF(new_tmpstr);
                Py_DECREF(new_tmpstr2);
            }
            else if (PyUnicode_Contains(PyList_GetItem(explist, i + 1), yargToken))
            {
                PyObject *tmpstr = PyUnicode_Replace(PyList_GetItem(explist, i + 1), yargToken, PyUnicode_FromString(""), -1);
                chpos = PyUnicode_Find(tmpstr, PyUnicode_FromString("["), 0, PyUnicode_GetLength(tmpstr), 1);

                if (chpos == 0)
                {
                    self->lexp[self->count].outchnls[i] = 0;
                }
                else
                {
                    self->lexp[self->count].outchnls[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(PyUnicode_Substring(tmpstr, 0, chpos)), NULL, 0));
                    PyObject *substr = PyUnicode_Substring(tmpstr, chpos, PyUnicode_GetLength(tmpstr));
                    Py_DECREF(tmpstr);
                    tmpstr = substr;
                }

                PyObject *new_tmpstr = PyUnicode_Replace(tmpstr, PyUnicode_FromString("["), PyUnicode_FromString(""), -1);
                PyObject *new_tmpstr2 = PyUnicode_Replace(new_tmpstr, PyUnicode_FromString("]"), PyUnicode_FromString(""), -1);
                self->lexp[self->count].output[i] = PyLong_AsLong(PyLong_FromString(PyUnicode_AsUTF8(new_tmpstr2), NULL, 0));
                Py_DECREF(tmpstr);
                Py_DECREF(new_tmpstr);
                Py_DECREF(new_tmpstr2);
            }
            else
            {
                PyObject *valueAsFloat = PyFloat_FromString(PyList_GetItem(explist, i + 1));
                self->lexp[self->count].values[i] = PyFloat_AsDouble(valueAsFloat);
                Py_DECREF(valueAsFloat);
            }
        }

        Py_DECREF(braceOpenToken);
        Py_DECREF(braceCloseToken);
        Py_DECREF(xargToken);
        Py_DECREF(yargToken);
        Py_DECREF(constToken);
        Py_DECREF(varDict);
        Py_DECREF(waitingDict);

        self->count++;
    }

    Py_XDECREF(sentence);
    Py_XDECREF(explist);
    Py_XDECREF(waitingList);
    Py_XDECREF(tmpchnl);

    Py_RETURN_NONE;
}

static PyObject *
Exprer_setVar(Exprer *self, PyObject *args, PyObject *kwds)
{
    int index;
    PyObject *varname = NULL, *value = NULL;
    static char *kwlist[] = {"varname", "value", NULL};

    if (! PyArg_ParseTupleAndKeywords(args, kwds, "OO", kwlist, &varname, &value))
        Py_RETURN_NONE;

    if (PyDict_GetItem(self->variables, varname))
    {
        index = PyLong_AsLong(PyDict_GetItem(self->variables, varname));
        self->lexp[index].values[0] = PyFloat_AsDouble(value);
    }

    Py_RETURN_NONE;
}

static PyObject *
Exprer_printNodes(Exprer *self)
{
    int i;

    for (i = 0; i < self->count; i++)
    {
        print_expr(self->lexp[i], i);
    }

    Py_RETURN_NONE;
};

/* Checked prepared input-bank access. */
static PyGetSetDef Exprer_getset[] =
{
    {"input", (getter)Exprer_get_input, (setter)Exprer_set_input, NULL, NULL},
    {NULL}
};

static PyMemberDef Exprer_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Exprer, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Exprer, stream), READONLY, "Stream object."},
    {NULL}  /* Sentinel */
};

static PyMethodDef Exprer_methods[] =
{
    {"setInput", (PyCFunction)Exprer_setInput, METH_O, "Replace the prepared input bank."},
    {"getServer", (PyCFunction)Exprer_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Exprer_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Exprer_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"stop", (PyCFunction)Exprer_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"printNodes", (PyCFunction)Exprer_printNodes, METH_NOARGS, "Print the list of nodes."},
    {"setVar", (PyCFunction)Exprer_setVar, METH_VARARGS | METH_KEYWORDS, "Sets a variable value."},
    {"setExpr", (PyCFunction)Exprer_setExpr, METH_O, "Sets a new expression."},
    {NULL}  /* Sentinel */
};

static PyType_Slot ExprerType_slots[] = {
    {Py_tp_dealloc, Exprer_dealloc},
    {Py_tp_doc, "Exprer objects. Resolve a prefix notation sentence at audio rate."},
    {Py_tp_traverse, Exprer_traverse},
    {Py_tp_clear, Exprer_clear},
    {Py_tp_methods, Exprer_methods},
    {Py_tp_members, Exprer_members},
    {Py_tp_getset, Exprer_getset},
    {Py_tp_new, Exprer_new},
    {0, NULL}
};

static PyType_Spec ExprerType_spec =
{
    "_pyo.Exprer_base",
    sizeof(Exprer),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ExprerType_slots
};

PyTypeObject *
PyoCreateExprerType(PyObject *module)
{
    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ExprerType_spec, NULL);
}

/************************************************************************************************/
/* Expr streamer object */
/************************************************************************************************/
/* Retained producer plus independently scheduled native component view. */
typedef struct
{
    asig_audio_HEAD
    PyObject *producer;
    asig_output dsp;
} Expr;

static void Expr_compute_next_data_frame(Expr *self)
{
    asig_output_process(&self->dsp);
}

static int Expr_traverse(Expr *self, visitproc visit, void *arg)
{
    Py_VISIT(self->server);
    Py_VISIT(self->stream);
    Py_VISIT(self->producer);
    Py_VISIT(self->mul.object);
    Py_VISIT(self->mul.stream);
    Py_VISIT(self->add.object);
    Py_VISIT(self->add.stream);

    return 0;
}

static int Expr_clear(Expr *self)
{
    if (self->server && self->stream)
    {
        Server_removeStream((Server *)self->server, Stream_getStreamId(self->stream));
    }

    if (self->stream)
    {
        Stream_unbindCore(self->stream);
    }

    asig_output_destroy(&self->dsp);
    Asig_ClearParameter(&self->mul);
    Asig_ClearParameter(&self->add);
    Py_CLEAR(self->producer);
    Py_CLEAR(self->server);

    return 0;
}

static void Expr_dealloc(Expr *self)
{
    pyo_GC_UNTRACK(self);
    Expr_clear(self);
    Py_CLEAR(self->stream);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject * Expr_getServer(Expr *self)
{
    GET_SERVER
}

static PyObject * Expr_getStream(Expr *self)
{
    GET_STREAM
}

static PyObject * Expr_play(Expr *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,0);
}

static PyObject * Expr_out(Expr *self, PyObject *args, PyObject *kwds)
{

    return Asig_Play((PyObject *)self,self->server,&self->dsp.base,args,kwds,1);
}

static PyObject * Expr_stop(Expr *self, PyObject *args, PyObject *kwds)
{

    return Asig_Stop(&self->dsp.base,args,kwds);
}

static PyObject * Expr_setMul(Expr *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_VALUE, Asig_SetMul, &self->dsp.base);
}

static PyObject * Expr_setAdd(Expr *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_VALUE, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Expr_setSub(Expr *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->add, PYO_PARAM_SUB, Asig_SetAdd, &self->dsp.base);
}

static PyObject * Expr_setDiv(Expr *self, PyObject *arg)
{

    return Asig_SetArithmeticParameter(arg, &self->mul, PYO_PARAM_DIV, Asig_SetMul, &self->dsp.base);
}

static PyObject * Expr_multiply(Expr *self, PyObject *arg)
{
    MULTIPLY
}

static PyObject * Expr_add(Expr *self, PyObject *arg)
{
    ADD
}

static PyObject * Expr_sub(Expr *self, PyObject *arg)
{
    SUB
}

static PyObject * Expr_div(Expr *self, PyObject *arg)
{
    DIV
}

static PyObject * Expr_inplace_multiply(Expr *self, PyObject *arg)
{
    INPLACE_MULTIPLY
}

static PyObject * Expr_inplace_add(Expr *self, PyObject *arg)
{
    INPLACE_ADD
}

static PyObject * Expr_inplace_sub(Expr *self, PyObject *arg)
{
    INPLACE_SUB
}

static PyObject * Expr_inplace_div(Expr *self, PyObject *arg)
{
    INPLACE_DIV
}

static PyObject * Expr_get_mul(Expr *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->mul, self->dsp.base.mul);
}

static int Expr_set_mul(Expr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Expr_setMul(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Expr_get_add(Expr *self, void *closure)
{
    (void)closure;

    return Asig_GetParameter(&self->add, self->dsp.base.add);
}

static int Expr_set_add(Expr *self, PyObject *value, void *closure)
{
    (void)closure;
    if (!value)
    {
        PyErr_SetString(PyExc_TypeError, "Cannot delete arithmetic parameters.");
        return -1;
    }

    PyObject *result = Expr_setAdd(self, value);
    if (!result)
    {
        return -1;
    }

    Py_DECREF(result);

    return 0;
}

static PyObject * Expr_new(PyTypeObject *type, PyObject *args, PyObject *kwds)
{
    PyObject *producer;
    int channel = 0;
    PyObject *mul = NULL, *add = NULL;
    /* Existing component constructor keyword order. */
    static char *keywords[] = {"mainSplitter", "chnl", "mul", "add", NULL};
    if (!PyArg_ParseTupleAndKeywords(args, kwds, "Oi|OO", keywords, &producer, &channel, &mul, &add))
    {
        return NULL;
    }

    if (!PyObject_TypeCheck(producer, PyoType_GetCurrent(PYO_RUNTIME_TYPE_EXPRER)))
    {
        PyErr_SetString(PyExc_TypeError, "Expected an initialized Exprer producer.");
        return NULL;
    }

    Exprer *source = (Exprer *)producer;
    if (channel < 0 || channel >= source->chnls)
    {
        PyErr_SetString(PyExc_ValueError, "Interpreter component channel is out of range.");
        return NULL;
    }

    const asig_stream *raw = asig_multi_output_get_output(&source->dsp, (size_t)channel);
    Expr *self = (Expr *)type->tp_alloc(type, 0);
    if (!self)
    {
        return NULL;
    }

    INIT_OBJECT_COMMON_DSP
    asig_server *server = &((Server *)self->server)->dsp;
    if (host_error(
        asig_output_init(
            &self->dsp,
            asig_server_get_sample_rate(server),
            asig_server_get_buffer_size(server),
            raw,
            NULL
        )
    ) < 0)
    {
        Py_DECREF(self);
        return NULL;
    }

    self->producer = Py_NewRef(producer);
    if (mul)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setMul", mul);
    }

    if (add)
    {
        PYO_CALL_METHOD_O_OR_RETURN_NULL(self, "setAdd", add);
    }

    Stream_setFunctionPtr(self->stream, PYO_AUDIO_CALLBACK(Expr_compute_next_data_frame));
    Stream_bindCore(self->stream, &self->dsp.base.stream);
    PYO_ADD_STREAM_OR_RETURN_NULL(self);

    return (PyObject *)self;
}

/* Checked native arithmetic properties. */
static PyGetSetDef Expr_getset[] =
{
    {"mul", (getter)Expr_get_mul, (setter)Expr_set_mul, NULL, NULL},
    {"add", (getter)Expr_get_add, (setter)Expr_set_add, NULL, NULL},
    {NULL}
};

/* Python type metadata for Expr_members. */
static PyMemberDef Expr_members[] =
{
    {"server", T_OBJECT_EX, offsetof(Expr, server), READONLY, "Pyo server."},
    {"stream", T_OBJECT_EX, offsetof(Expr, stream), READONLY, "Stream object."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for Expr_methods. */
static PyMethodDef Expr_methods[] =
{
    {"getServer", (PyCFunction)Expr_getServer, METH_NOARGS, "Returns server object."},
    {"_getStream", (PyCFunction)Expr_getStream, METH_NOARGS, "Returns stream object."},
    {"play", (PyCFunction)Expr_play, METH_VARARGS | METH_KEYWORDS, "Starts computing without sending sound to soundcard."},
    {"out", (PyCFunction)Expr_out, METH_VARARGS | METH_KEYWORDS, "Starts computing and sends sound to soundcard channel speficied by argument."},
    {"stop", (PyCFunction)Expr_stop, METH_VARARGS | METH_KEYWORDS, "Stops computing."},
    {"setMul", (PyCFunction)Expr_setMul, METH_O, "Sets Expr mul factor."},
    {"setAdd", (PyCFunction)Expr_setAdd, METH_O, "Sets Expr add factor."},
    {"setSub", (PyCFunction)Expr_setSub, METH_O, "Sets inverse add factor."},
    {"setDiv", (PyCFunction)Expr_setDiv, METH_O, "Sets inverse mul factor."},
    {NULL}  /*Sentinel */
};

/* Python type metadata for ExprType_slots. */
static PyType_Slot ExprType_slots[] = {
    {Py_tp_dealloc, Expr_dealloc},
    {Py_tp_doc, "Expr objects. Reads one channel from a Exprer."},
    {Py_tp_traverse, Expr_traverse},
    {Py_tp_clear, Expr_clear},
    {Py_tp_methods, Expr_methods},
    {Py_tp_members, Expr_members},
    {Py_tp_getset, Expr_getset},
    {Py_nb_add, Expr_add},
    {Py_nb_subtract, Expr_sub},
    {Py_nb_multiply, Expr_multiply},
    {Py_nb_true_divide, Expr_div},
    {Py_nb_inplace_add, Expr_inplace_add},
    {Py_nb_inplace_subtract, Expr_inplace_sub},
    {Py_nb_inplace_multiply, Expr_inplace_multiply},
    {Py_nb_inplace_true_divide, Expr_inplace_div},
    {Py_tp_new, Expr_new},
    {0, NULL}
};

/* Python type metadata for ExprType_spec. */
static PyType_Spec ExprType_spec =
{
    "_pyo.Expr_base",
    sizeof(Expr),
    0,
    Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    ExprType_slots
};

PyTypeObject * PyoCreateExprType(PyObject *module)
{

    return (PyTypeObject *)PyType_FromModuleAndSpec(module, &ExprType_spec, NULL);
}