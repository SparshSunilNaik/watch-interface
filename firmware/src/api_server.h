// Watch API over esp_http_server, delegating every request to the shared
// ApiRouter (the same code the simulator serves through cpp-httplib).
#pragma once

#include <cstddef>

#include "protocol/api_router.h"

struct httpd_req;  // esp_http_server.h

namespace elma::esp {

class ApiServer {
 public:
  ApiServer(ApiRouter& router, size_t max_body) : router_(router), max_body_(max_body) {}
  bool start(int port);
  void stop();

 private:
  static int handle(httpd_req* req);  // esp_err_t handler(httpd_req_t*)
  ApiRouter& router_;
  size_t max_body_;
  void* server_ = nullptr;
};

}  // namespace elma::esp
