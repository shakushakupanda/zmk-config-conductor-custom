zephyr_include_directories(include)

# Studio の通信定義は app のビルド中に生成されるので、同じ app に加える
target_sources_ifdef(CONFIG_CONDUCTOR_LEDS app PRIVATE src/leds.c)
target_sources_ifdef(CONFIG_CONDUCTOR_LAYER_COLOR app PRIVATE src/layer_color.c)
target_sources_ifdef(CONFIG_CONDUCTOR_USER_MACRO app PRIVATE src/umacro.c)
target_sources_ifdef(CONFIG_CONDUCTOR_AUTO_SLEEP app PRIVATE src/auto_sleep.c)
target_sources_ifdef(CONFIG_CONDUCTOR_POWER_OFF app PRIVATE src/power_off.c)
