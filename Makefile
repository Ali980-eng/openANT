CXX ?= g++
CXXFLAGS ?= -std=c++20
OPENCF_INCLUDE ?= C:/GitHub/openCF/include
OPENETL_INCLUDE ?= C:/GitHub/openETL/include
BIN_DIR ?= bin
.DEFAULT_GOAL := compile-all

ifeq ($(OS),Windows_NT)
EXE := .exe
else
EXE :=
endif

.PHONY: all compile-v1 compile-v2 compile-v3 compile-std compile-all clean

all: compile-all

compile-v1: $(BIN_DIR)
	$(CXX) $(CXXFLAGS) -I"$(OPENCF_INCLUDE)" src/antv1.cpp -o "$(BIN_DIR)/antv1$(EXE)"

compile-v2: $(BIN_DIR)
	$(CXX) $(CXXFLAGS) -I"$(OPENCF_INCLUDE)" -I"$(OPENETL_INCLUDE)" src/antv2.cpp -o "$(BIN_DIR)/antv2$(EXE)"

compile-v3: $(BIN_DIR)
	$(CXX) $(CXXFLAGS) -I"$(OPENCF_INCLUDE)" src/antv3.cpp -o "$(BIN_DIR)/antv3$(EXE)"

# Keep the previous v2 target name for existing scripts.
compile-std: compile-v2

compile-all: compile-v1 compile-v2 compile-v3

$(BIN_DIR):
	mkdir $(BIN_DIR)

clean:
ifeq ($(OS),Windows_NT)
	if exist "$(BIN_DIR)\antv1.exe" del /Q "$(BIN_DIR)\antv1.exe"
	if exist "$(BIN_DIR)\antv2.exe" del /Q "$(BIN_DIR)\antv2.exe"
	if exist "$(BIN_DIR)\antv3.exe" del /Q "$(BIN_DIR)\antv3.exe"
else
	rm -f "$(BIN_DIR)/antv1" "$(BIN_DIR)/antv2" "$(BIN_DIR)/antv3"
endif
