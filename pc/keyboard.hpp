// Single key presses from the console, without Enter. Falls back to nothing if the input is not a console.
#pragma once

#ifdef _WIN32
#include <conio.h>
#include <io.h>
#include <cstdio>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cstdio>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#endif

// A click into a Windows console starts a text selection, and the program stops at its next output until
// the selection ends. On a CAN bus that looks like a dead device, so switch it off.
inline void keep_console_running()
{
#ifdef _WIN32
	const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
	DWORD mode = 0;
	if (GetConsoleMode(input, &mode))
	{
		SetConsoleMode(input, (mode & ~static_cast<DWORD>(ENABLE_QUICK_EDIT_MODE)) | ENABLE_EXTENDED_FLAGS);
	}
#endif
}

class Keyboard
{
public:
	Keyboard()
	{
#ifdef _WIN32
		console = 0 != _isatty(_fileno(stdin));
#else
		console = isatty(STDIN_FILENO) && 0 == tcgetattr(STDIN_FILENO, &before);
		if (console)
		{
			termios raw = before;
			raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
			tcsetattr(STDIN_FILENO, TCSANOW, &raw);
		}
#endif
	}
	~Keyboard()
	{
#ifndef _WIN32
		if (console)
		{
			tcsetattr(STDIN_FILENO, TCSANOW, &before);
		}
#endif
	}
	Keyboard(const Keyboard &) = delete;
	Keyboard &operator=(const Keyboard &) = delete;

	bool is_console() const { return console; }

	int read() // -1 if no key was pressed
	{
#ifdef _WIN32
		return (console && _kbhit()) ? _getch() : -1;
#else
		pollfd input = { STDIN_FILENO, POLLIN, 0 };
		unsigned char key = 0;
		return (console && poll(&input, 1, 0) > 0 && 1 == ::read(STDIN_FILENO, &key, 1)) ? key : -1;
#endif
	}

private:
	bool console = false;
#ifndef _WIN32
	termios before = {};
#endif
};
