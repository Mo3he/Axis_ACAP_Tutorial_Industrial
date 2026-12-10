PROG = ind_opcua
SRCS = main.cpp
PKGS = axevent axparameter glib-2.0

# The app is C++, so it's built with the C++ compiler ($CXX).
# open62541 is a static library, built by the Dockerfile; --static asks
# pkg-config for everything it needs.
# No -Werror here, so it builds while TODOs are still open.
CXXFLAGS += -std=c++17 -Wall -Wextra $(shell pkg-config --cflags open62541 $(PKGS))
# -s leaves out the debug information, so the package is much smaller.
LDFLAGS += -s
LDLIBS += $(shell pkg-config --static --libs open62541) $(shell pkg-config --libs $(PKGS))

all: $(PROG)

$(PROG): $(SRCS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

clean:
	rm -f $(PROG) *.eap *LICENSE.txt
