from pyo import *

s = Server(nchnls=2, audio="jack").boot()

sf = SfPlayer(SNDS_PATH+"/transparent.aif", loop=True)

verbs = CvlVerb(sf, bal=[i/100 for i in range(100)], size=1024, mul=0.01, add=0).out()

s.gui(locals())
