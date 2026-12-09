PROG = ind_modbus
SRCS = main.cpp
PKGS = axevent axparameter gio-2.0 glib-2.0

# The app is C++, so it's built with the C++ compiler ($CXX).
CXXFLAGS += -std=c++17 -Wall -Wextra -Werror $(shell pkg-config --cflags $(PKGS))
LDLIBS += $(shell pkg-config --libs $(PKGS))

all: $(PROG)

$(PROG): $(SRCS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

clean:
	rm -f $(PROG) *.eap *LICENSE.txt
