# 原生 Win32 备份工具构建脚本（MinGW-w64）
# 用法：在本目录执行 mingw32-make，产物为 dist\TarBackupFlow.exe

# 若 MinGW-w64 不在 PATH 中，可在此改成绝对路径，例如 C:/msys64/mingw64/bin/g++.exe
CXX := g++
CC := gcc
WINDRES := windres

MKDIR = powershell -NoProfile -Command "if (-not (Test-Path -LiteralPath '$1')) { New-Item -ItemType Directory -Path '$1' -Force | Out-Null }"

CXXFLAGS := -O2 -std=c++17 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 \
            -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type -municode -pthread \
            -Isrc -Ithird_party/zlib -Ithird_party/zstd
CFLAGS := -O3 -DNDEBUG -DZSTD_DISABLE_ASM -Ithird_party/zlib -Ithird_party/zstd
LDFLAGS := -mwindows -static -pthread \
           -lcomctl32 -lcomdlg32 -lgdi32 -lshell32 -lshlwapi -lole32 -loleaut32 -luuid \
           -luser32 -ladvapi32 -lkernel32

SRC_DIR := src
BUILD := build
OBJ := $(BUILD)/obj
APP := $(BUILD)/TarBackupFlow.exe
FINAL := dist/TarBackupFlow.exe

CPP_SRCS := $(wildcard $(SRC_DIR)/*.cpp)
CPP_OBJS := $(patsubst $(SRC_DIR)/%.cpp,$(OBJ)/%.o,$(CPP_SRCS))

ZLIB_FILES := adler32.c compress.c crc32.c deflate.c infback.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c
ZLIB_OBJS := $(addprefix $(OBJ)/zlib_,$(ZLIB_FILES:.c=.o))
ZSTD_OBJ := $(OBJ)/zstd_amalgamated.o
RES_OBJ := $(OBJ)/app_resources.o
MANIFEST_OBJ := $(OBJ)/default-manifest.o

.PHONY: all clean selftest

all: $(FINAL)

$(FINAL): $(APP)
	@$(call MKDIR,dist)
	@powershell -NoProfile -ExecutionPolicy Bypass -File publish.ps1 -SourceExe "$(APP)" -OutputExe "$(FINAL)"
	@echo [完成] $(FINAL)

$(APP): $(CPP_OBJS) $(ZLIB_OBJS) $(ZSTD_OBJ) $(RES_OBJ) $(MANIFEST_OBJ)
	@echo [链接] $@
	@$(CXX) $(CXXFLAGS) -o $@ $(filter-out $(MANIFEST_OBJ),$^) -B$(abspath $(OBJ)) $(LDFLAGS)

$(OBJ)/%.o: $(SRC_DIR)/%.cpp
	@$(call MKDIR,$(OBJ))
	@echo [编译] $<
	@$(CXX) $(CXXFLAGS) -c $< -o $@

$(OBJ)/zlib_%.o: third_party/zlib/%.c
	@$(call MKDIR,$(OBJ))
	@echo [编译] $<
	@$(CC) $(CFLAGS) -c $< -o $@

$(ZSTD_OBJ): third_party/zstd/zstd.c
	@$(call MKDIR,$(OBJ))
	@echo [编译] zstd 单文件源码
	@$(CC) $(CFLAGS) -c $< -o $@

$(RES_OBJ): $(SRC_DIR)/app_resources.rc $(SRC_DIR)/app_resources.h $(SRC_DIR)/app.ico
	@$(call MKDIR,$(OBJ))
	@echo [资源] $<
	@cd $(SRC_DIR) && $(WINDRES) -c 65001 -i app_resources.rc -o ../$(RES_OBJ) -O coff

$(MANIFEST_OBJ): $(SRC_DIR)/app_manifest.rc $(SRC_DIR)/app_resources.h $(SRC_DIR)/app.manifest
	@$(call MKDIR,$(OBJ))
	@echo [清单] $<
	@cd $(SRC_DIR) && $(WINDRES) -c 65001 -i app_manifest.rc -o ../$(MANIFEST_OBJ) -O coff

clean:
	@powershell -NoProfile -Command "Remove-Item -Recurse -Force -ErrorAction SilentlyContinue build,dist"
	@echo [清理] 构建产物已清除。

selftest: $(FINAL)
	@powershell -NoProfile -Command "$$p = Start-Process -FilePath '$(FINAL)' -ArgumentList '--selftest' -Wait -PassThru; exit $$p.ExitCode"
