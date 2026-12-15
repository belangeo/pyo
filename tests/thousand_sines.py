from pyo import *
import random

s = Server(nchnls=2, audio="jack").boot()

a = Sine(freq=[random.uniform(200, 300) for i in range(1000)], mul=0.001).out()

s.gui(locals())
