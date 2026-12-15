// test stand-in for the framework's rt32.h: only what src/saves.c uses
#pragma once
#include <stdio.h>
#define rt_log(...) (fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
