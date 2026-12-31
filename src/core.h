#pragma once
enum { PROFILE_COUNT=15 };
const char *core_name(int index);
int core_check(const char *dir);
int core_set(const char *dir,int target);
