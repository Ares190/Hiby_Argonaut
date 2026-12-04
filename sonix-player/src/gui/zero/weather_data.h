#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#define ZERO_WEATHER_CITIES 5
typedef struct {
 char name[96], region[96], country[64];
 double latitude, longitude;
} zero_weather_city_t;
typedef struct { double temperature; int code; bool day; time_t observed; } zero_weather_value_t;
bool zero_weather_parse(const char *json, zero_weather_value_t *out);
int zero_weather_parse_cities(const char *json, zero_weather_city_t *out, int capacity);
bool zero_weather_fetch(const zero_weather_city_t *city, zero_weather_value_t *out);
int zero_weather_find(const char *name,const char *language,zero_weather_city_t *out, int capacity);
