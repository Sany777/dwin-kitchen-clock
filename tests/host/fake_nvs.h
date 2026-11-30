#pragma once

#include <stdbool.h>

extern bool fake_nvs_open_fails;
extern unsigned int fake_nvs_commits;
extern unsigned int fake_nvs_open_handles;
extern bool fake_nvs_write_fails;
extern bool fake_nvs_commit_fails;
extern unsigned int fake_nvs_readonly_opens;
