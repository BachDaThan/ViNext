#include "esp_err.h"
typedef int gpio_num_t;
#define GPIO_NUM_2 2
#define GPIO_NUM_22 22
#define GPIO_NUM_25 25
#define GPIO_NUM_26 26
#define GPIO_MODE_OUTPUT 2
esp_err_t gpio_reset_pin(gpio_num_t p);
esp_err_t gpio_set_direction(gpio_num_t p, int mode);
esp_err_t gpio_set_level(gpio_num_t p, uint32_t level);
