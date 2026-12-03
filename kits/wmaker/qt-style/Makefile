# The NeXT-look Qt style (Qt 6), from NEXTSPACE-J: make; make install DESTDIR=...
# Installed as whitegate-nextstyle.so, so it doesn't clash with NEXTSPACE-J's
# own copy; both answer to QT_STYLE_OVERRIDE=nextspace.
PKGS = Qt6Widgets
CXXFLAGS ?= -O2 -g
QT_CXXFLAGS = -fPIC -std=c++17 -Wall $(shell pkg-config --cflags $(PKGS))
LIBS = $(shell pkg-config --libs $(PKGS))
MOC = $(shell pkg-config --variable=libexecdir Qt6Core)/moc
PLUGINDIR = $(shell pkg-config --variable=libdir Qt6Core)/qt6/plugins/styles

nextspacestyle.so: nextspacestyle.o moc_nextspacestyle.o
	$(CXX) -shared -o $@ $^ $(LDFLAGS) $(LIBS)
moc_nextspacestyle.cpp: nextspacestyle.h nextspacestyle.json
	$(MOC) $(shell pkg-config --cflags $(PKGS)) $< -o $@
%.o: %.cpp nextspacestyle.h
	$(CXX) $(QT_CXXFLAGS) $(CXXFLAGS) -c $< -o $@
install: nextspacestyle.so
	install -D -m 644 nextspacestyle.so $(DESTDIR)$(PLUGINDIR)/whitegate-nextstyle.so
clean:
	rm -f *.o *.so moc_*.cpp
.PHONY: install clean
