#include "weather_data.h"
#include "src/system/core/json.h"
#include "src/system/net/http.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool zero_weather_parse(const char *text, zero_weather_value_t *out) {
 json_doc_t d;
 if(!text || !json_parse(text,&d)) return false;
 int cur=json_get(&d,json_root(&d),"current");
 double temp=json_double(&d,json_get(&d,cur,"temperature_2m"),NAN);
 int code=(int)json_obj_long(&d,cur,"weather_code",-1);
 time_t observed=(time_t)json_obj_llong(&d,cur,"time",0);
 bool ok=isfinite(temp) && temp>=-100 && temp<=80 && code>=0 && code<=99 && observed>0;
 if(ok) *out=(zero_weather_value_t){temp,code,json_obj_long(&d,cur,"is_day",1)!=0,observed};
 json_free(&d); return ok;
}
int zero_weather_parse_cities(const char *text,zero_weather_city_t *out,int cap) {
 json_doc_t d;
 if(!text || cap<=0 || !json_parse(text,&d)) return 0;
 int arr=json_get(&d,json_root(&d),"results"),count=0;
 for(int i=0;i<json_len(&d,arr) && count<cap;i++) {
  int t=json_at(&d,arr,i);zero_weather_city_t c={0};
  c.latitude=json_double(&d,json_get(&d,t,"latitude"),NAN);
  c.longitude=json_double(&d,json_get(&d,t,"longitude"),NAN);
  json_obj_str(&d,t,"name",c.name,sizeof(c.name));
  json_obj_str(&d,t,"admin1",c.region,sizeof(c.region));
  json_obj_str(&d,t,"country",c.country,sizeof(c.country));
  if(c.name[0] && isfinite(c.latitude) && fabs(c.latitude)<=90 && isfinite(c.longitude) && fabs(c.longitude)<=180) out[count++]=c;
 }
 json_free(&d);return count;
}
bool zero_weather_fetch(const zero_weather_city_t *c,zero_weather_value_t *out) {
 char url[384],*body=NULL;
 snprintf(url,sizeof(url),"https://api.open-meteo.com/v1/forecast?latitude=%.5f&longitude=%.5f&current=temperature_2m,weather_code,is_day&timeformat=unixtime&forecast_days=1",c->latitude,c->longitude);
 if(!http_get(url,&body,NULL,16384,8))return false;
 bool ok=zero_weather_parse(body,out);free(body);return ok;
}
int zero_weather_find(const char *name,const char *language,zero_weather_city_t *out,int cap) {
 char encoded[768],url[1024],*body=NULL;
 if(!name || strlen(name)>190)return -1;
 http_url_encode(name,encoded,sizeof(encoded));
 snprintf(url,sizeof(url),"https://geocoding-api.open-meteo.com/v1/search?name=%s&count=5&language=%s&format=json",encoded,language);
 if(!http_get(url,&body,NULL,32768,8))return -1;
 int count=zero_weather_parse_cities(body,out,cap);free(body);return count;
}
