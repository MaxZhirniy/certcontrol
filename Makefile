CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -Wpedantic -O2
LDLIBS = -lcrypto
SRC = src
SOURCES = $(addprefix $(SRC)/,main.cpp Menu.cpp Certificate.cpp Storage.cpp Operations.cpp Auth.cpp)
HEADERS = $(addprefix $(SRC)/,Menu.h Certificate.h Storage.h Operations.h Auth.h)
DESKTOP_SOURCES = $(addprefix $(SRC)/,qt/Desktop.cpp qt/Registry.cpp qt/PostgresSession.cpp Certificate.cpp Storage.cpp)
DESKTOP_HEADERS = $(addprefix $(SRC)/,qt/Registry.h qt/PostgresSession.h Certificate.h Storage.h)
PKG_CONFIG ?= pkg-config
QT_CFLAGS = $(shell $(PKG_CONFIG) --cflags Qt6Widgets libpq)
QT_LIBS = $(shell $(PKG_CONFIG) --libs Qt6Widgets libpq)

certcontrol: $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@ $(LDLIBS)

clean:
	rm -f certcontrol certcontrol-gui

.PHONY: clean all desktop
.DEFAULT_GOAL := all
all: certcontrol certcontrol-gui

certcontrol-gui: $(DESKTOP_SOURCES) $(DESKTOP_HEADERS)
	$(CXX) $(CXXFLAGS) -fPIC $(QT_CFLAGS) $(DESKTOP_SOURCES) -o $@ $(QT_LIBS)

desktop: certcontrol-gui
	./certcontrol-gui

install-desktop: certcontrol-gui
	install -d "$(DESTDIR)$(PREFIX)/lib/certcontrol/sql" "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/share/applications"
	install -m 644 $(SRC)/sql/queries.sql "$(DESTDIR)$(PREFIX)/lib/certcontrol/sql/"
	install -m 755 certcontrol-gui "$(DESTDIR)$(PREFIX)/lib/certcontrol/"
	printf '%s\n' "$(CURDIR)/database" > "$(DESTDIR)$(PREFIX)/lib/certcontrol/cluster-path"
	sed 's|^Exec=.*|Exec="$(PREFIX)/bin/certcontrol-gui"|' $(SRC)/certcontrol.desktop > "$(DESTDIR)$(PREFIX)/share/applications/certcontrol.desktop"
	printf '%s\n' '#!/bin/sh' 'exec "$(PREFIX)/lib/certcontrol/certcontrol-gui" "$$@"' > "$(DESTDIR)$(PREFIX)/bin/certcontrol-gui"
	chmod 755 "$(DESTDIR)$(PREFIX)/bin/certcontrol-gui"

PREFIX ?= $(HOME)/.local
.PHONY: install-desktop

db-init db-start db-stop db-status db-password db-upgrade:
	./$(SRC)/scripts/database.sh $(@:db-%=%)

db-backup:
	./$(SRC)/scripts/database.sh backup "$(FILE)"

.PHONY: db-init db-start db-stop db-status db-password db-upgrade db-backup

db-check:
	./$(SRC)/scripts/database.sh check

.PHONY: db-check
