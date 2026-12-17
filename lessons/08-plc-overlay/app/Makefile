PROG = ind_overlay
SRCS = main.cpp
PKGS = axparameter gio-2.0 glib-2.0 libcurl

# The app is C++, so it's built with the C++ compiler ($CXX).
CXXFLAGS += -std=c++17 -Wall -Wextra -Werror $(shell pkg-config --cflags $(PKGS))
LDLIBS += $(shell pkg-config --libs $(PKGS))

all: $(PROG)

$(PROG): $(SRCS) format.h
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(SRCS) $(LDLIBS)

clean:
	rm -f $(PROG) *.eap *LICENSE.txt
