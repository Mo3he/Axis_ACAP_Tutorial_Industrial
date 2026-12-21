PROG = ind_uaclient
SRCS = main.cpp
PKGS = axevent axparameter gio-2.0 glib-2.0 libcurl

# The app is C++, so it's built with the C++ compiler ($CXX).
# open62541 is a static library, built by the Dockerfile; --static asks
# pkg-config for everything it needs.
CXXFLAGS += -std=c++17 -Wall -Wextra -Werror $(shell pkg-config --cflags open62541 $(PKGS))
# When the linker joins the static library and the app (LTO), GCC 13 warns about
# a variable in open62541's own client code (ua_client.c). That is the library's
# code, not ours, so this one warning isn't an error. Ours still are.
CXXFLAGS += -Wno-error=maybe-uninitialized
# -s leaves out the debug information, so the package is much smaller.
LDFLAGS += -s
LDLIBS += $(shell pkg-config --static --libs open62541) $(shell pkg-config --libs $(PKGS))

all: $(PROG)

$(PROG): $(SRCS) nodes.h
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(SRCS) $(LDLIBS)

clean:
	rm -f $(PROG) *.eap *LICENSE.txt
