@echo off
gcc -std=c17 -Wall -Wextra -pedantic -g -o samson src/main.c src/samson.c src/reciter.c src/render.c src/debug.c src/str.c
