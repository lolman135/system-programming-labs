#ifndef HW_STATUS_H
#define HW_STATUS_H

typedef enum
{
  HW_OK = 0,
  HW_NACK,
  HW_TIMEOUT,
  HW_ERROR,
  HW_EINVAL,
  HW_EID,
  HW_ERANGE,
  HW_EVERIFY
} hw_status_t;

const char *hw_status_str(hw_status_t st);

#endif
