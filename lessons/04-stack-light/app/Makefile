PROG = ind_light
SRCS = main.cpp
PKGS = vdostream axparameter glib-2.0

# The app is C++, so it's built with the C++ compiler ($CXX).
# OpenCV and open62541 are static libraries, built by the Dockerfile;
# --static asks pkg-config for everything they need.
CXXFLAGS += -std=c++17 -Wall -Wextra -Werror $(shell pkg-config --cflags opencv4 open62541 $(PKGS))
# -s leaves out the debug information, so the package is much smaller.
LDFLAGS += -s
LDLIBS += $(shell pkg-config --static --libs opencv4 open62541) $(shell pkg-config --libs $(PKGS))

all: $(PROG)

$(PROG): $(SRCS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

clean:
	rm -f $(PROG) *.eap *LICENSE.txt
