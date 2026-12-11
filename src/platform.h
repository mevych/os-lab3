#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

void time_str(char *buf, size_t size);
int64_t mono_ms();
void sleep_ms(int64_t ms);
long my_pid();
std::string self_path();
