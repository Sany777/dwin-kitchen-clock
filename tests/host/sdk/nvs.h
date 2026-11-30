#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

typedef unsigned int nvs_handle_t;
typedef enum { NVS_READONLY, NVS_READWRITE } nvs_open_mode_t;

esp_err_t
nvs_open(const char *name, nvs_open_mode_t mode, nvs_handle_t *handle);
void
nvs_close(nvs_handle_t handle);
esp_err_t
nvs_commit(nvs_handle_t handle);
esp_err_t
nvs_get_str(nvs_handle_t handle, const char *key, char *value, size_t *length);
esp_err_t
nvs_get_blob(nvs_handle_t handle, const char *key, void *value, size_t *length);
esp_err_t
nvs_get_u32(nvs_handle_t handle, const char *key, uint32_t *value);
esp_err_t
nvs_get_i32(nvs_handle_t handle, const char *key, int32_t *value);
esp_err_t
nvs_set_str(nvs_handle_t handle, const char *key, const char *value);
esp_err_t
nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, size_t length);
esp_err_t
nvs_set_u32(nvs_handle_t handle, const char *key, uint32_t value);
esp_err_t
nvs_set_i32(nvs_handle_t handle, const char *key, int32_t value);
