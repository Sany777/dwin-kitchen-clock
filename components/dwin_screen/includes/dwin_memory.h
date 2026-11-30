#pragma once

#include "dwin_data_types.h"
#include "dwin_common.h"


void dwin_memory_write(const dwin_data_t *main_data, data_identification_t setting);
void dwin_memory_read(dwin_data_t *main_data, data_identification_t setting);
void dwin_memory_read_all(dwin_data_t *main_data);
void dwin_memory_read_offset(int32_t *offset);
void dwin_memory_write_offset(int32_t offset);
esp_err_t dwin_memory_save_agenda(const char *text);
esp_err_t dwin_memory_clear_credential(data_identification_t setting);
