# Without a display (CONFIG_BOOTBOX_DISPLAY=n) the component stays empty
set(SOURCES "")
if(CONFIG_BOOTBOX_DISPLAY)
    set(SOURCES "esp_lcd_touch_axs5106.c")
endif()
idf_component_register(SRCS ${SOURCES}
                    INCLUDE_DIRS "include"
                    REQUIRES esp_lcd esp_driver_gpio esp_driver_i2c)
