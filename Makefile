SHELL = /bin/sh
CXX := g++ -std=c++11 
# flags adicionais para o compilador
CXXFLAGS += -I. -Iinclude
SRC_DIR := src
OBJ_DIR := obj
BIN_DIR := bin
INC_DIR := .
OUTPUTS_DIR := outputs
RESULTS_DIR := results


# Executable
EXE := $(BIN_DIR)/cube

# Sources: inclusão de main.cpp e todos os arquivos .c e .cpp nos diretórios src, chess, renderer e input
SRCS := main.cpp \
	$(wildcard $(SRC_DIR)/*.c) $(wildcard $(SRC_DIR)/*.cpp) \
	$(wildcard chess/*.cpp) $(wildcard renderer/*.cpp) $(wildcard input/*.cpp)

# Object: geração de arquivos objeto correspondentes aos arquivos fonte
OBJ := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(notdir $(filter %.cpp,$(SRCS)))) \
	$(patsubst %.c,$(OBJ_DIR)/%.o,$(notdir $(filter %.c,$(SRCS))))
#OBJ := $(patsubst $(SRC_DIR)/%.c, $(OBJ_DIR)/%.o, $(SRC))


# System: detecção do sistema operacional para definir as bibliotecas de link apropriadas
SYSTEM_UNAME := $(shell uname -s)
ifeq ($(SYSTEM_UNAME),Linux)
	LDLIBS := -lm -lGLU -lGL -lGLEW -lglfw 
endif
ifeq ($(SYSTEM_UNAME),Darwin)
	LDLIBS := -lm -framework OpenGL -L/opt/local/lib/ -lglm -lGLEW -lglfw
endif

.PHONY: all clean

# Targets
all: $(EXE)

$(EXE): $(OBJ) | $(BIN_DIR)
	$(CXX) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(CFLAGS) -I$(INC_DIR) -c $< -o $@

$(OBJ_DIR)/%.o: %.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(CFLAGS) -I$(INC_DIR) -c $< -o $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(CFLAGS) -I$(INC_DIR) -c $< -o $@

# Regras adicionais para subdiretórios (chess, renderer, input)
$(OBJ_DIR)/%.o: chess/%.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(CFLAGS) -Ichess -I$(INC_DIR) -c $< -o $@

$(OBJ_DIR)/%.o: renderer/%.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(CFLAGS) -Irenderer -I$(INC_DIR) -c $< -o $@

$(OBJ_DIR)/%.o: input/%.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) $(CFLAGS) -Iinput -I$(INC_DIR) -c $< -o $@

$(BIN_DIR) $(OBJ_DIR):
	mkdir -p $@

# Clean target para remover arquivos de objeto, binários e resultados 
clean:
	@$(RM) -rv $(BIN_DIR) $(OBJ_DIR) $(OUTPUTS_DIR)/*.* $(RESULTS_DIR)/*.*

# Run target para compilar e executar o programa
run: all
	./$(EXE)
-include $(OBJ:.o=.d)

