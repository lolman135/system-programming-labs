#include "hw_status.h"

const char *hw_status_str(hw_status_t st)
{
  switch (st)
  {
    case HW_OK:
      return "OK";
    case HW_NACK:
      return "NACK";
    case HW_TIMEOUT:
      return "TIMEOUT";
    case HW_ERROR:
      return "ERROR";
    case HW_EINVAL:
      return "EINVAL";
    case HW_EID:
      return "EID";
    case HW_ERANGE:
      return "ERANGE";
    case HW_EVERIFY:
      return "EVERIFY";
  }
  return "UNKNOWN";
}
