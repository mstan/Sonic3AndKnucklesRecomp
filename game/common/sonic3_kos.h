#pragma once
#include <stddef.h>
#include <stdint.h>
int s3_kos_prepare_original_image(const uint8_t *image, size_t size);
int s3_kos_owns(uint32_t pc);
int s3_kos_instruction(uint32_t pc);
int s3_kos_execute(uint32_t pc);
