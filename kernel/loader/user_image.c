// SPDX-License-Identifier: MIT
#include "lumira/user_image.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/heap.h"
#include "lumira/pmm.h"
#include "lumira/vmm.h"
#include "user_pe.h"

struct UserImage {
  UserImageMemory memory;
  UserImageView view;
  size_t allocated;
  uint64_t pages[];
};

static UserImageStatus map_region(UserImage* image,
                                  uint64_t address,
                                  uint64_t span,
                                  const unsigned char* file,
                                  size_t bytes,
                                  VmmAccess access);
static UserImageStatus
finish_load(UserImage* image, const UserPeLayout* layout, const unsigned char* file);

UserImageStatus user_image_load(const UserImageMemory* memory,
                                const unsigned char* file,
                                size_t bytes,
                                UserImage** out) {
  if (memory == NULL || memory->heap == NULL || memory->physical == NULL ||
      memory->kernel == NULL || memory->direct_map == 0 || file == NULL || out == NULL) {
    return USER_IMAGE_INVALID_ARGUMENT;
  }
  UserPeLayout layout;
  if (!user_pe_layout(file, bytes, &layout)) {
    return USER_IMAGE_INVALID_FORMAT;
  }
  uint64_t capacity = layout.stack_span / PMM_PAGE_SIZE;
  for (size_t i = 0; i < layout.count; ++i) {
    capacity += layout.regions[i].span / PMM_PAGE_SIZE;
  }
  void* block;
  HeapStatus heap_status =
      heap_allocate(memory->heap, sizeof(UserImage) + (capacity * sizeof(uint64_t)), &block);
  if (heap_status != HEAP_OK) {
    return heap_status == HEAP_CORRUPT ? USER_IMAGE_CORRUPT : USER_IMAGE_NO_MEMORY;
  }
  UserImage* image = block;
  image->memory = *memory;
  image->view =
      (UserImageView){NULL, layout.entry, layout.stack_top - layout.stack_span, layout.stack_top};
  image->allocated = 0;
  VmmStatus root_status = vmm_create_user(memory->kernel, &image->view.address_space);
  if (root_status != VMM_OK) {
    if (heap_free(memory->heap, block) != HEAP_OK) {
      return USER_IMAGE_CORRUPT;
    }
    return root_status == VMM_OUT_OF_MEMORY ? USER_IMAGE_NO_MEMORY : USER_IMAGE_CORRUPT;
  }
  UserImageStatus status = finish_load(image, &layout, file);
  if (status != USER_IMAGE_OK) {
    return user_image_unload(image) == USER_IMAGE_OK ? status : USER_IMAGE_CORRUPT;
  }
  *out = image;
  return USER_IMAGE_OK;
}

UserImageStatus user_image_query(const UserImage* image, UserImageView* out) {
  if (image == NULL || out == NULL) {
    return USER_IMAGE_INVALID_ARGUMENT;
  }
  *out = image->view;
  return USER_IMAGE_OK;
}

UserImageStatus user_image_unload(UserImage* image) {
  if (image == NULL) {
    return USER_IMAGE_INVALID_ARGUMENT;
  }
  VmmStatus status = vmm_destroy(image->view.address_space);
  if (status != VMM_OK) {
    return status == VMM_ACTIVE ? USER_IMAGE_BUSY : USER_IMAGE_CORRUPT;
  }
  // The destroyed root no longer references any of the recorded data pages.
  for (size_t i = 0; i < image->allocated; ++i) {
    if (pmm_free(image->memory.physical, image->pages[i]) != PMM_OK) {
      return USER_IMAGE_CORRUPT;
    }
  }
  return heap_free(image->memory.heap, image) == HEAP_OK ? USER_IMAGE_OK : USER_IMAGE_CORRUPT;
}

static UserImageStatus
finish_load(UserImage* image, const UserPeLayout* layout, const unsigned char* file) {
  for (size_t i = 0; i < layout->count; ++i) {
    const UserPeRegion* region = &layout->regions[i];
    UserImageStatus status = map_region(image,
                                        layout->base + region->offset,
                                        region->span,
                                        file + region->source,
                                        region->bytes,
                                        region->access);
    if (status != USER_IMAGE_OK) {
      return status;
    }
  }
  return map_region(image, image->view.stack_base, layout->stack_span, NULL, 0, VMM_READ_WRITE);
}

static UserImageStatus map_region(UserImage* image,
                                  uint64_t address,
                                  uint64_t span,
                                  const unsigned char* file,
                                  size_t bytes,
                                  VmmAccess access) {
  for (uint64_t offset = 0; offset < span; offset += PMM_PAGE_SIZE) {
    uint64_t physical;
    PmmStatus result = pmm_allocate(image->memory.physical, &physical);
    if (result != PMM_OK) {
      return result == PMM_OUT_OF_MEMORY ? USER_IMAGE_NO_MEMORY : USER_IMAGE_CORRUPT;
    }
    image->pages[image->allocated++] = physical;
    unsigned char* page = (unsigned char*)(uintptr_t)(image->memory.direct_map + physical);
    size_t copy = offset < bytes ? bytes - offset : 0;
    if (copy > PMM_PAGE_SIZE) {
      copy = PMM_PAGE_SIZE;
    }
    for (size_t i = 0; i < PMM_PAGE_SIZE; ++i) {
      page[i] = i < copy ? file[offset + i] : 0;
    }
    VmmStatus status = vmm_map(image->view.address_space, address + offset, physical, access);
    if (status != VMM_OK) {
      return status == VMM_OUT_OF_MEMORY ? USER_IMAGE_NO_MEMORY : USER_IMAGE_CORRUPT;
    }
  }
  return USER_IMAGE_OK;
}
