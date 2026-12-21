PROG = ind_enip
SRCS = main.cpp
PKGS = axparameter gio-2.0 glib-2.0

# The app is C++, so it's built with the C++ compiler ($CXX).
# libplctag is a static library, built in the Dockerfile and installed in the SDK.
CXXFLAGS += -std=c++17 -Wall -Wextra -Werror -DLIBPLCTAG_STATIC=1 $(shell pkg-config --cflags $(PKGS))
LDLIBS += -lplctag_static -latomic -lm -pthread $(shell pkg-config --libs $(PKGS))

all: $(PROG)

$(PROG): $(SRCS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

clean:
	rm -f $(PROG) *.eap *LICENSE.txt
