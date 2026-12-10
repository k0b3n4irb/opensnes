# opensnes-apustream — a file to stream into APU RAM -> the entries of the
# apustream module: ROM parts with their header records, the entry table.
TOOL        := opensnes-apustream
VERSION     := 1.0.0
SRCS        := $(wildcard src/*.c) ../common/cli.c ../common/incfile.c
HDRS        := $(wildcard src/*.h) ../common/cli.h ../common/incfile.h
INCLUDES    := -Isrc -I../common
include ../tool.mk
