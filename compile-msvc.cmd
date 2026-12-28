@echo off
cl /std:c17 /W4 /Zi /Fe:samson.exe src/main.c src/samson.c src/reciter.c src/render.c src/debug.c src/str.c
