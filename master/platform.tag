<?xml version='1.0' encoding='UTF-8' standalone='yes' ?>
<tagfile doxygen_version="1.15.0">
  <compound kind="file">
    <name>ebisu_curl.h</name>
    <path>curl/include/</path>
    <filename>ebisu__curl_8h.html</filename>
    <class kind="struct">ebisu_curl_http_t</class>
    <member kind="typedef">
      <type>struct ebisu_curl_http_t</type>
      <name>ebisu_curl_http_t</name>
      <anchorfile>ebisu__curl_8h.html</anchorfile>
      <anchor>aebd49d5ac829df2cc65d295d6df2872a</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_curl_http_init</name>
      <anchorfile>ebisu__curl_8h.html</anchorfile>
      <anchor>aba64603aad2d06b0889f43c4f4911a97</anchor>
      <arglist>(ebisu_curl_http_t *http, CURL *curl)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_dns_probe.h</name>
    <path>dns_probe/include/</path>
    <filename>ebisu__dns__probe_8h.html</filename>
    <class kind="struct">ebisu_dns_server_t</class>
    <class kind="struct">ebisu_dns_probe_socket_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_DNS_PROBE_DETAIL_SIZE</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a5674603bfeb9796aa2e38d94c7af80b9</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_dns_probe_result_t</type>
      <name>ebisu_dns_probe_result_t</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a46187ce59f6e730e69c75fca926a8464</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_dns_server_t</type>
      <name>ebisu_dns_server_t</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>ab8200e51096daf747464484e49ab3a25</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_dns_probe_socket_t</type>
      <name>ebisu_dns_probe_socket_t</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a287377415d3178c2eceab38b9f6c7da6</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_dns_probe_result_t</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a4acf05f6db48f7f1298d0d1a62cd13b8</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_DNS_PROBE_ANSWERED</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a4acf05f6db48f7f1298d0d1a62cd13b8ad82ff265013af3d97d2b7f0756c4f5ae</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_DNS_PROBE_NOT_NEEDED</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a4acf05f6db48f7f1298d0d1a62cd13b8a14b07e791558ba0f7c5d4ce737bbe3e4</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_DNS_PROBE_SILENT</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a4acf05f6db48f7f1298d0d1a62cd13b8a4a29066f4e9277a5d2d7a053dc8dc696</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>ebisu_dns_probe_result_t</type>
      <name>ebisu_dns_probe</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a50ed0a1893bde9bdc0d4fd0d76f2bd2e</anchor>
      <arglist>(ebisu_dns_t *dns, const char *host, uint32_t timeout_ms, char *detail, size_t detail_size)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_dns_probe_result_t</type>
      <name>ebisu_dns_probe_wait</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a554189e6bce75cab64eb2ff883555d2e</anchor>
      <arglist>(ebisu_dns_t *dns, ebisu_system_t *system, const char *host, uint32_t timeout_ms, uint32_t every_ms, uint32_t max_ms, char *detail, size_t detail_size)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_dns_probe_result_t</type>
      <name>ebisu_dns_probe_servers</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a31bc113ff095e1378de0cbcd9a827b6a</anchor>
      <arglist>(ebisu_dns_t *dns, const char *host, const ebisu_dns_server_t *servers, size_t count, uint32_t timeout_ms, char *detail, size_t detail_size)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_dns_probe_socket_init</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a93885c453451937efdf49a889e4b4433</anchor>
      <arglist>(ebisu_dns_probe_socket_t *sock, ebisu_socket_t *inner, ebisu_dns_t *dns, uint32_t timeout_ms)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_dns_probe_socket_set_servers</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a0bdb2f4e19c931056900ef54071f5ab3</anchor>
      <arglist>(ebisu_dns_probe_socket_t *sock, const ebisu_dns_server_t *servers, size_t count)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_dns_probe_socket_set_logger</name>
      <anchorfile>ebisu__dns__probe_8h.html</anchorfile>
      <anchor>a291c2266fc60fe785a8899bc070d9989</anchor>
      <arglist>(ebisu_dns_probe_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_freertos.h</name>
    <path>freertos/include/</path>
    <filename>ebisu__freertos_8h.html</filename>
    <class kind="struct">ebisu_freertos_system_t</class>
    <class kind="struct">ebisu_freertos_lock_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_FREERTOS_STACK_DEPTH_TYPE</name>
      <anchorfile>ebisu__freertos_8h.html</anchorfile>
      <anchor>ac2696f0e6a7946ae76f9dcf23d0b7006</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_FREERTOS_DYNAMIC_ALLOCATION</name>
      <anchorfile>ebisu__freertos_8h.html</anchorfile>
      <anchor>a9f82b2fbbe5beede03ceaedafcbf098e</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_FREERTOS_STATIC_ALLOCATION</name>
      <anchorfile>ebisu__freertos_8h.html</anchorfile>
      <anchor>ae8bdb5968e2eef74b2fc3b63d38887e0</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_freertos_system_t</type>
      <name>ebisu_freertos_system_t</name>
      <anchorfile>ebisu__freertos_8h.html</anchorfile>
      <anchor>a35bfb21cbea1c9141c665e33fd0e4c75</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_freertos_lock_t</type>
      <name>ebisu_freertos_lock_t</name>
      <anchorfile>ebisu__freertos_8h.html</anchorfile>
      <anchor>a170cb77d0d6ef3f250c4bc3b29ad34ec</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_freertos_system_init</name>
      <anchorfile>ebisu__freertos_8h.html</anchorfile>
      <anchor>aa4076c8635747b8cdcb3aafa1cef6c72</anchor>
      <arglist>(ebisu_freertos_system_t *system, EBISU_FREERTOS_STACK_DEPTH_TYPE stack_depth, UBaseType_t priority)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_freertos_system_set_clock</name>
      <anchorfile>ebisu__freertos_8h.html</anchorfile>
      <anchor>adef96b9854e888bc6d50d6c060f89426</anchor>
      <arglist>(ebisu_freertos_system_t *system, ebisu_clock_t *clock)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_freertos_lock_init</name>
      <anchorfile>ebisu__freertos_8h.html</anchorfile>
      <anchor>a08120ee945a8e4de0160b0a869bbc575</anchor>
      <arglist>(ebisu_freertos_lock_t *lock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_freertos_lock_destroy</name>
      <anchorfile>ebisu__freertos_8h.html</anchorfile>
      <anchor>ac3b0ccbdcbdeb00894abd9cdea75a8a1</anchor>
      <arglist>(ebisu_freertos_lock_t *lock)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_freertos_tcp.h</name>
    <path>freertos/include/</path>
    <filename>ebisu__freertos__tcp_8h.html</filename>
    <class kind="struct">ebisu_freertos_tcp_socket_t</class>
    <member kind="typedef">
      <type>struct ebisu_freertos_tcp_socket_t</type>
      <name>ebisu_freertos_tcp_socket_t</name>
      <anchorfile>ebisu__freertos__tcp_8h.html</anchorfile>
      <anchor>ac76e3f5add9f8ab619cd5e9130a8e420</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_freertos_tcp_socket_init</name>
      <anchorfile>ebisu__freertos__tcp_8h.html</anchorfile>
      <anchor>a1b74656a70bd4b1cc01b3f576dac6b5d</anchor>
      <arglist>(ebisu_freertos_tcp_socket_t *sock, unsigned int to_recv, unsigned int to_send)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_freertos_tcp_socket_set_connect_timeout</name>
      <anchorfile>ebisu__freertos__tcp_8h.html</anchorfile>
      <anchor>a329363d9752af31ddf33ae2b96a4c70b</anchor>
      <arglist>(ebisu_freertos_tcp_socket_t *sock, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_freertos_tcp_socket_set_logger</name>
      <anchorfile>ebisu__freertos__tcp_8h.html</anchorfile>
      <anchor>a48d08f53a9326318cbd859cd2c73bac7</anchor>
      <arglist>(ebisu_freertos_tcp_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_freertos_tcp_socket_set_setup</name>
      <anchorfile>ebisu__freertos__tcp_8h.html</anchorfile>
      <anchor>aee3e5e1d7b8e2e417c9dc9b46e0bfd80</anchor>
      <arglist>(ebisu_freertos_tcp_socket_t *sock, ebisu_socket_setup_t setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_freertos_tcp_socket_init_options</name>
      <anchorfile>ebisu__freertos__tcp_8h.html</anchorfile>
      <anchor>ac80f51584a79f613a4174a6daed5512d</anchor>
      <arglist>(ebisu_freertos_tcp_socket_t *sock, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_dns_t *</type>
      <name>ebisu_freertos_tcp_dns</name>
      <anchorfile>ebisu__freertos__tcp_8h.html</anchorfile>
      <anchor>ae91093d17312ea40d2d99195fd7ec1ab</anchor>
      <arglist>(void)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_loggers.h</name>
    <path>loggers/include/</path>
    <filename>ebisu__loggers_8h.html</filename>
    <class kind="struct">ebisu_stdio_logger_t</class>
    <class kind="struct">ebisu_file_logger_t</class>
    <class kind="struct">ebisu_syslog_logger_t</class>
    <class kind="struct">ebisu_syslog_udp_logger_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_LOGGER_LINE_MAX</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>aaaba6b703a496d36011f3ed67f7a3c16</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_FILE_LOGGER_PATH_MAX</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a8543d8ffa3a5d892e78ae76c3e2fed64</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_SYSLOG_APP_NAME_MAX</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a91c53e44c6758709fe6c764aaed8bdb4</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_SYSLOG_HOSTNAME_MAX</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>aaf092499f0d496dfd986426cab270645</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_stdio_logger_t</type>
      <name>ebisu_stdio_logger_t</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>af950fdb3bc5970c19df9a555b5c4a2d5</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_logger_init_error_t</type>
      <name>ebisu_logger_init_error_t</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a97cf514cf8d511dc92c82005db753c6e</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_file_logger_t</type>
      <name>ebisu_file_logger_t</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>acecd6878da9f2626e30da4c9074288d4</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_syslog_logger_t</type>
      <name>ebisu_syslog_logger_t</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a55fde67d4b86a9cff859e46a8efe7ef5</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_syslog_udp_logger_t</type>
      <name>ebisu_syslog_udp_logger_t</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a6a4e3d7e2e384662726b1bd3e1ec003a</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_logger_init_error_t</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>ad06a45264c57e68b24181de97da8bb94</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_LOGGER_INIT_ERROR_NONE</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>ad06a45264c57e68b24181de97da8bb94aa6455adec57ecc3614ea607e601926a3</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_LOGGER_INIT_ERROR_ARGUMENT</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>ad06a45264c57e68b24181de97da8bb94a9c1848edb29023230b6a677180fcdc99</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_LOGGER_INIT_ERROR_LOOKUP</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>ad06a45264c57e68b24181de97da8bb94a73dd021ebc968a9fb8d118bab653aaec</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_LOGGER_INIT_ERROR_OPEN</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>ad06a45264c57e68b24181de97da8bb94ad522fd521b237424d78a66e4f75e8686</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_stdio_logger_init</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a55127ee3552c0955bacb707e171b5f44</anchor>
      <arglist>(ebisu_stdio_logger_t *logger, FILE *file, ebisu_log_level_t level)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_file_logger_init</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a02839ea72f80c38b497a285151a75f80</anchor>
      <arglist>(ebisu_file_logger_t *logger, const char *path, size_t max_bytes, ebisu_log_level_t level, ebisu_lock_t *lock, ebisu_logger_init_error_t *out_error)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_file_logger_set_timestamps</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a64336f85d8e94c93dbdb0eded3c2944f</anchor>
      <arglist>(ebisu_file_logger_t *logger, bool timestamps)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_file_logger_close</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a4587548bb94ad17353dc244f0c6d1541</anchor>
      <arglist>(ebisu_file_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_syslog_logger_init</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a41d3ab3fbe1515afef8ffbc1867c39f0</anchor>
      <arglist>(ebisu_syslog_logger_t *logger, int facility, ebisu_log_level_t level)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_syslog_udp_logger_init</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a5e5a99b8980545e40ef76a38360b84ea</anchor>
      <arglist>(ebisu_syslog_udp_logger_t *logger, const char *host, uint16_t port, const char *hostname, const char *app_name, int facility, ebisu_log_level_t level, ebisu_logger_init_error_t *out_error)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_syslog_udp_logger_close</name>
      <anchorfile>ebisu__loggers_8h.html</anchorfile>
      <anchor>a3aa22eaf0023ce6aaf7c44b769138a10</anchor>
      <arglist>(ebisu_syslog_udp_logger_t *logger)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_lwip.h</name>
    <path>lwip/include/</path>
    <filename>ebisu__lwip_8h.html</filename>
    <class kind="struct">ebisu_lwip_tcp_socket_t</class>
    <member kind="typedef">
      <type>struct ebisu_lwip_tcp_socket_t</type>
      <name>ebisu_lwip_tcp_socket_t</name>
      <anchorfile>ebisu__lwip_8h.html</anchorfile>
      <anchor>ab3bd5a78381e0827f205ae764c8fcc4e</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_lwip_tcp_socket_init</name>
      <anchorfile>ebisu__lwip_8h.html</anchorfile>
      <anchor>ae9fb34462eccc07146fc2c9db2fef48f</anchor>
      <arglist>(ebisu_lwip_tcp_socket_t *sock, unsigned int to_recv, unsigned int to_send)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_lwip_tcp_socket_set_connect_timeout</name>
      <anchorfile>ebisu__lwip_8h.html</anchorfile>
      <anchor>a81fa1fe1889a741851597d7d15cc27d1</anchor>
      <arglist>(ebisu_lwip_tcp_socket_t *sock, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_lwip_tcp_socket_set_logger</name>
      <anchorfile>ebisu__lwip_8h.html</anchorfile>
      <anchor>a0a23477cca116d58834dbf6e4e5b10a4</anchor>
      <arglist>(ebisu_lwip_tcp_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_lwip_tcp_socket_set_keepalive</name>
      <anchorfile>ebisu__lwip_8h.html</anchorfile>
      <anchor>a9ad37c9e16728839d8efa0c3bb812120</anchor>
      <arglist>(ebisu_lwip_tcp_socket_t *sock, unsigned int idle_s, unsigned int interval_s, unsigned int count)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_lwip_tcp_socket_set_nodelay</name>
      <anchorfile>ebisu__lwip_8h.html</anchorfile>
      <anchor>a3b9b93e378f56f8839f48a3564741d2d</anchor>
      <arglist>(ebisu_lwip_tcp_socket_t *sock, bool nodelay)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_lwip_tcp_socket_set_setup</name>
      <anchorfile>ebisu__lwip_8h.html</anchorfile>
      <anchor>a689e2d103099b4dbc820c9611787e264</anchor>
      <arglist>(ebisu_lwip_tcp_socket_t *sock, ebisu_socket_setup_t setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_lwip_tcp_socket_init_options</name>
      <anchorfile>ebisu__lwip_8h.html</anchorfile>
      <anchor>ac9604ab53e3132de7be1c1c2b264d76d</anchor>
      <arglist>(ebisu_lwip_tcp_socket_t *sock, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_dns_t *</type>
      <name>ebisu_lwip_dns</name>
      <anchorfile>ebisu__lwip_8h.html</anchorfile>
      <anchor>a94ece5e80fe5e8f6986dc96e8748fbdd</anchor>
      <arglist>(void)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_mbedtls.h</name>
    <path>mbedtls/include/</path>
    <filename>ebisu__mbedtls_8h.html</filename>
    <class kind="struct">ebisu_mbedtls_tls_t</class>
    <class kind="struct">ebisu_mbedtls_socket_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_MBEDTLS_SETS_RNG</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>ab9f3e76d7e9c40331d2c88e9ab8c933e</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_MBEDTLS_SUITES_MAX</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a8273415b3ec768401f03c79f9fe6022e</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mbedtls_tls_t</type>
      <name>ebisu_mbedtls_tls_t</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>aae2211f4880481ca89ebeda2c81f08f0</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mbedtls_socket_t</type>
      <name>ebisu_mbedtls_socket_t</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>ad23c56f0dfcb307ef1af753279523f9e</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_mbedtls_tls_init</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a6361669ef5f00bb0a3ca2c243c0e32b5</anchor>
      <arglist>(ebisu_mbedtls_tls_t *tls, const unsigned char *ca, size_t ca_size, int *out_error)</arglist>
    </member>
    <member kind="function">
      <type>mbedtls_ssl_config *</type>
      <name>ebisu_mbedtls_tls_config</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a9bc64be69d423f56fc0fef57934cba8e</anchor>
      <arglist>(ebisu_mbedtls_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_mbedtls_tls_init_options</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>acfbf2cbd8cf98118eb8257184a039149</anchor>
      <arglist>(ebisu_mbedtls_tls_t *tls, const ebisu_tls_options_t *options, int *out_error)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_mbedtls_tls_set_verify</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a96a7bd80131796ffeca813304b294907</anchor>
      <arglist>(ebisu_mbedtls_tls_t *tls, ebisu_tls_verify_t verify, const unsigned char *pin)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mbedtls_tls_free</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>ab86dbd0f0ac75ceb587fd8b19128aaa0</anchor>
      <arglist>(ebisu_mbedtls_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mbedtls_socket_init</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a01d7f2e770693bad198923c60da99a51</anchor>
      <arglist>(ebisu_mbedtls_socket_t *sock, ebisu_socket_t *transport, ebisu_mbedtls_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_mbedtls_socket_init_options</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>add1de28694163b7f5055d81fd74fefd9</anchor>
      <arglist>(ebisu_mbedtls_socket_t *sock, ebisu_socket_t *transport, ebisu_mbedtls_tls_t *tls, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mbedtls_socket_set_setup</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>acdb0f313e409608ff440e66ef814a46d</anchor>
      <arglist>(ebisu_mbedtls_socket_t *sock, ebisu_socket_setup_t setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mbedtls_socket_set_handshake_timeout</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a4c7400447203aad107f53996283486dd</anchor>
      <arglist>(ebisu_mbedtls_socket_t *sock, ebisu_system_t *system, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mbedtls_socket_set_clock</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a5a585d6e421c64c646b6ffb83fa5b2bc</anchor>
      <arglist>(ebisu_mbedtls_socket_t *sock, ebisu_clock_t *clock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mbedtls_socket_set_logger</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a96077bf9eb7956f90a0a92643fe6c2c3</anchor>
      <arglist>(ebisu_mbedtls_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_mbedtls_socket_get_protocol</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a7d856d4dbb0184cc58ad64b34d6d92cd</anchor>
      <arglist>(const ebisu_mbedtls_socket_t *sock)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_mbedtls_socket_get_cipher</name>
      <anchorfile>ebisu__mbedtls_8h.html</anchorfile>
      <anchor>a888a21004ed7d10309707f233a3acb17</anchor>
      <arglist>(const ebisu_mbedtls_socket_t *sock)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_mosquitto.h</name>
    <path>mosquitto/include/</path>
    <filename>ebisu__mosquitto_8h.html</filename>
    <class kind="struct">ebisu_mosquitto_mqtt_t</class>
    <member kind="typedef">
      <type>bool(*</type>
      <name>EBISU_MOSQUITTO_CB_SET_UP</name>
      <anchorfile>ebisu__mosquitto_8h.html</anchorfile>
      <anchor>ab6153402f371332f219f7fa4029119fa</anchor>
      <arglist>)(struct mosquitto *mosq, void *userdata)</arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mosquitto_mqtt_t</type>
      <name>ebisu_mosquitto_mqtt_t</name>
      <anchorfile>ebisu__mosquitto_8h.html</anchorfile>
      <anchor>ab3a49c106f631d4151af91485e97c32a</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mosquitto_mqtt_init</name>
      <anchorfile>ebisu__mosquitto_8h.html</anchorfile>
      <anchor>a9a6412ffef01d190f809cf3af0e006ba</anchor>
      <arglist>(ebisu_mosquitto_mqtt_t *mqtt)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mosquitto_mqtt_destroy</name>
      <anchorfile>ebisu__mosquitto_8h.html</anchorfile>
      <anchor>a9005ebf44d97052c326ee9624f77954a</anchor>
      <arglist>(ebisu_mosquitto_mqtt_t *mqtt)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mosquitto_mqtt_set_ca</name>
      <anchorfile>ebisu__mosquitto_8h.html</anchorfile>
      <anchor>a5f3c640191508868bc59bc75a249b066</anchor>
      <arglist>(ebisu_mosquitto_mqtt_t *mqtt, const char *ca_file, const char *ca_path)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mosquitto_mqtt_set_cb_set_up</name>
      <anchorfile>ebisu__mosquitto_8h.html</anchorfile>
      <anchor>a296b0ef7f8cc3e9047a903bc31d7dd8e</anchor>
      <arglist>(ebisu_mosquitto_mqtt_t *mqtt, EBISU_MOSQUITTO_CB_SET_UP cb, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_mosquitto_mqtt_set_timeout</name>
      <anchorfile>ebisu__mosquitto_8h.html</anchorfile>
      <anchor>ae362aa07488362681c7784ba6ecbb9fc</anchor>
      <arglist>(ebisu_mosquitto_mqtt_t *mqtt, uint32_t timeout_ms)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_openssl.h</name>
    <path>openssl/include/</path>
    <filename>ebisu__openssl_8h.html</filename>
    <class kind="struct">ebisu_openssl_socket_t</class>
    <class kind="struct">ebisu_openssl_tls_t</class>
    <member kind="typedef">
      <type>struct ebisu_openssl_socket_t</type>
      <name>ebisu_openssl_socket_t</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a4dc56053c784610a590ee3fceb160913</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_openssl_tls_t</type>
      <name>ebisu_openssl_tls_t</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a0b259235952ff790e57847975a85bf3f</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_openssl_tls_init</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a84f158d5a9df8cdf84c1da5f627e0ca1</anchor>
      <arglist>(ebisu_openssl_tls_t *tls, const char *ca_file, const char *ca_path, unsigned long *out_error)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_openssl_tls_init_options</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a8149927ca645bc81ee6995978b2f0079</anchor>
      <arglist>(ebisu_openssl_tls_t *tls, const ebisu_tls_options_t *options, unsigned long *out_error)</arglist>
    </member>
    <member kind="function">
      <type>SSL_CTX *</type>
      <name>ebisu_openssl_tls_ssl_ctx</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>acfa69f8f2a12dab10beca8b0e12576df</anchor>
      <arglist>(ebisu_openssl_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_tls_free</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>af15941ca02f6af688cce18ee10115528</anchor>
      <arglist>(ebisu_openssl_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_openssl_tls_set_verify</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>aba563d2537454c08028164a09a93ddd0</anchor>
      <arglist>(ebisu_openssl_tls_t *tls, ebisu_tls_verify_t verify, const unsigned char *pin)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_openssl_tls_set_session_lifetime</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a1fec6feb9e3a3009306db7aecd02c53b</anchor>
      <arglist>(ebisu_openssl_tls_t *tls, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_socket_init</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>adbc237cc5b52c24a208886300ee0a8a2</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, unsigned int to_recv, unsigned int to_send)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_socket_set_connect_timeout</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a360ec4c1f29d9ab30a4b41aaeedb560d</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_socket_set_handshake_timeout</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a89e844a1a8d83c60654a351164c0711c</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_socket_set_setup</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>afa70ec6f06ffe838c88d6f59def30ba8</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, ebisu_socket_setup_t setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_openssl_socket_init_options</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a0c49ecd8787e67e39254265c72b2c89a</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, ebisu_openssl_tls_t *tls, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_socket_set_tls</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>afaa27f5cdf52db44f1a2d3532e901cb1</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, ebisu_openssl_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_socket_set_clock</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>ad504ec9246a218a4cd22974b77da48f7</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, ebisu_clock_t *clock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_socket_set_logger</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a85279e489e808b094e800a9f6d544878</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_socket_set_keepalive</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>ae4e42852de91009d47a8b8bc54514920</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, unsigned int idle_s, unsigned int interval_s, unsigned int count)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_openssl_socket_set_nodelay</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>acdbbc62d3e2c6d09d001c13c1fcffc4a</anchor>
      <arglist>(ebisu_openssl_socket_t *sock, bool nodelay)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_openssl_socket_get_protocol</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>a7586f63055adc4c3545043ec9ba245ac</anchor>
      <arglist>(const ebisu_openssl_socket_t *sock)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_openssl_socket_get_cipher</name>
      <anchorfile>ebisu__openssl_8h.html</anchorfile>
      <anchor>ad349643c6602f01d97b4c594284544c1</anchor>
      <arglist>(const ebisu_openssl_socket_t *sock)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_platform_socket.h</name>
    <path>platform_socket/include/</path>
    <filename>ebisu__platform__socket_8h.html</filename>
    <includes id="ebisu__posix_8h" name="ebisu_posix.h" local="no" import="no" module="no" objc="no">ebisu_posix.h</includes>
    <includes id="ebisu__openssl_8h" name="ebisu_openssl.h" local="no" import="no" module="no" objc="no">ebisu_openssl.h</includes>
    <class kind="struct">ebisu_platform_tls_socket_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_PLATFORM_TCP_KEEPALIVE</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a0646fef498d1e10f3a157ca0975ae8b7</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_PLATFORM_TLS_CA_SYSTEM</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>ad779672c0f377e29bc260bac2edafb88</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_PLATFORM_TLS_CA_MEMORY</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>aeadbd045e1b93f79275394e6022eb7d7</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_PLATFORM_TLS_CA_FILE</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a6f16b0a85f12c33b8b5ef0ed9e043eee</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_PLATFORM_TLS_RESUMPTION</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a0c077b2f77994b173b1467fe3b85f08b</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>ebisu_posix_tcp_socket_t</type>
      <name>ebisu_platform_tcp_socket_t</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a0cb64f15f32b5877b7af44cefe90f4e9</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>ebisu_openssl_tls_t</type>
      <name>ebisu_platform_tls_t</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>ae5fbf19ad0407f164b02f25ece33192c</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_platform_tls_socket_t</type>
      <name>ebisu_platform_tls_socket_t</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a447990eb60bad607a012c2321ec68c0b</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>ebisu_socket_t *</type>
      <name>ebisu_platform_tcp_socket_init</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a0270a0c8517abadee14afaf53f4dd576</anchor>
      <arglist>(ebisu_platform_tcp_socket_t *sock, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_platform_tls_library_compiled</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a48568339c9238ff9ebd1035a7d7bdd2b</anchor>
      <arglist>(void)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_platform_tls_library_running</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a84c781c08c25ea512622ae45acec7ed2</anchor>
      <arglist>(void)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_platform_tls_init</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>ab9ed53d32ab8fea7bd4ee0cd8441ac82</anchor>
      <arglist>(ebisu_platform_tls_t *tls, const ebisu_tls_options_t *options, long *out_error)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_platform_tls_free</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a52edbfb68f5c4c09bf2235294726777a</anchor>
      <arglist>(ebisu_platform_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_socket_t *</type>
      <name>ebisu_platform_tls_socket_init</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a9b5957f60d0006c5ccb6fd6825ac4fe9</anchor>
      <arglist>(ebisu_platform_tls_socket_t *sock, ebisu_platform_tls_t *tls, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_platform_tls_socket_get_protocol</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>a5ea3a38a95028570c1592396e6b70c70</anchor>
      <arglist>(const ebisu_platform_tls_socket_t *sock)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_platform_tls_socket_get_cipher</name>
      <anchorfile>ebisu__platform__socket_8h.html</anchorfile>
      <anchor>aad74655b83efcd071981dafb507c0064</anchor>
      <arglist>(const ebisu_platform_tls_socket_t *sock)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_polarssl.h</name>
    <path>polarssl/include/</path>
    <filename>ebisu__polarssl_8h.html</filename>
    <class kind="struct">ebisu_polarssl_tls_t</class>
    <class kind="struct">ebisu_polarssl_socket_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_POLARSSL_SETS_RNG</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a21a3da78345972d22e0aadf2a967558d</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_POLARSSL_SUITES_MAX</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a8453a19ec38c5692e59a16ac6d0c5d32</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>void(*</type>
      <name>EBISU_POLARSSL_SETUP</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a8e4860952758bb38add9a8d7d4736f65</anchor>
      <arglist>)(ssl_context *ssl, void *userdata)</arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_polarssl_tls_t</type>
      <name>ebisu_polarssl_tls_t</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a5dfaf40d68da7d0245c0eb28fcb6da36</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_polarssl_socket_t</type>
      <name>ebisu_polarssl_socket_t</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a7bd1a0da6a5c47c1fcf380dc6e1aabdd</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_polarssl_tls_init</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a7bca3df8a1a6e32cb4e97f20a78f986e</anchor>
      <arglist>(ebisu_polarssl_tls_t *tls, const unsigned char *ca, size_t ca_size, int *out_error)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_polarssl_tls_init_options</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>ad77e5db199775f602ac6fa92691589de</anchor>
      <arglist>(ebisu_polarssl_tls_t *tls, const ebisu_tls_options_t *options, int *out_error)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_polarssl_tls_set_setup</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a0c8da8ed8e71435451d22193b1067210</anchor>
      <arglist>(ebisu_polarssl_tls_t *tls, EBISU_POLARSSL_SETUP setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_polarssl_tls_set_verify</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a9aeb54f74814f195bcc405c2346054d2</anchor>
      <arglist>(ebisu_polarssl_tls_t *tls, ebisu_tls_verify_t verify, const unsigned char *pin)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_polarssl_tls_free</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a167fef53860214d88e5fb1c6f38ef8da</anchor>
      <arglist>(ebisu_polarssl_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_polarssl_socket_init</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a13867e35e860bf56706c27594da78317</anchor>
      <arglist>(ebisu_polarssl_socket_t *sock, ebisu_socket_t *transport, ebisu_polarssl_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_polarssl_socket_init_options</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a86d349aa548f2036cb697025d5b492eb</anchor>
      <arglist>(ebisu_polarssl_socket_t *sock, ebisu_socket_t *transport, ebisu_polarssl_tls_t *tls, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_polarssl_socket_set_setup</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a87d943689a5ab2fb3feef49bce229c8e</anchor>
      <arglist>(ebisu_polarssl_socket_t *sock, ebisu_socket_setup_t setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_polarssl_socket_set_handshake_timeout</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>ad544b7355ba7da1a80c7274154804ba1</anchor>
      <arglist>(ebisu_polarssl_socket_t *sock, ebisu_system_t *system, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_polarssl_socket_set_clock</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a963745e6b5b75159dc93e5e12f1f67fe</anchor>
      <arglist>(ebisu_polarssl_socket_t *sock, ebisu_clock_t *clock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_polarssl_socket_set_logger</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>abc4c2117dd37bc0a6119d8a75c5a5a43</anchor>
      <arglist>(ebisu_polarssl_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_polarssl_socket_get_protocol</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>aae89766d14d11fba1e697a4ef5b28faf</anchor>
      <arglist>(const ebisu_polarssl_socket_t *sock)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_polarssl_socket_get_cipher</name>
      <anchorfile>ebisu__polarssl_8h.html</anchorfile>
      <anchor>a993fafb9dd6b345685d679d3d144997e</anchor>
      <arglist>(const ebisu_polarssl_socket_t *sock)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_posix.h</name>
    <path>posix/include/</path>
    <filename>ebisu__posix_8h.html</filename>
    <class kind="struct">ebisu_posix_lock_t</class>
    <class kind="struct">ebisu_posix_tcp_socket_t</class>
    <member kind="typedef">
      <type>struct ebisu_posix_lock_t</type>
      <name>ebisu_posix_lock_t</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a22d27d681115334fe2e1410cbb2b9226</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_posix_tcp_socket_t</type>
      <name>ebisu_posix_tcp_socket_t</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a1941abd23c970fe42f21d3f35f74c27c</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>ebisu_system_t *</type>
      <name>ebisu_posix_system</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a1d2bbb9e6c2952242e1c6738ad24f8d4</anchor>
      <arglist>(void)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_posix_lock_init</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a3710d3f8057c11c20aacfaa5091a566d</anchor>
      <arglist>(ebisu_posix_lock_t *lock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_posix_lock_destroy</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a48ff6977e6c447af50911fefb115690d</anchor>
      <arglist>(ebisu_posix_lock_t *lock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_posix_tcp_socket_init</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>ada1a619f5d6a52ef81a99146c3e5a744</anchor>
      <arglist>(ebisu_posix_tcp_socket_t *sock, unsigned int to_recv, unsigned int to_send)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_posix_tcp_socket_set_connect_timeout</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a74385ad20a29d1423a6dfbb4791721e6</anchor>
      <arglist>(ebisu_posix_tcp_socket_t *sock, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_posix_tcp_socket_set_logger</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>ab539ab2b2a720c63f4e834fb767638d0</anchor>
      <arglist>(ebisu_posix_tcp_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_posix_tcp_socket_set_keepalive</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a85df467645fd56578a01002c2e806316</anchor>
      <arglist>(ebisu_posix_tcp_socket_t *sock, unsigned int idle_s, unsigned int interval_s, unsigned int count)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_posix_tcp_socket_set_nodelay</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a410e747506716d681e42d72dac4d38de</anchor>
      <arglist>(ebisu_posix_tcp_socket_t *sock, bool nodelay)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_posix_tcp_socket_set_setup</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a389113cfb88fe76117a192705a6778d9</anchor>
      <arglist>(ebisu_posix_tcp_socket_t *sock, ebisu_socket_setup_t setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_posix_tcp_socket_init_options</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>ad62069e7923c7e5e7a2cc5746f538955</anchor>
      <arglist>(ebisu_posix_tcp_socket_t *sock, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_dns_t *</type>
      <name>ebisu_posix_dns</name>
      <anchorfile>ebisu__posix_8h.html</anchorfile>
      <anchor>a936dbbfb8728fa54cca04689019fd52e</anchor>
      <arglist>(void)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_schannel.h</name>
    <path>schannel/include/</path>
    <filename>ebisu__schannel_8h.html</filename>
    <class kind="struct">ebisu_schannel_socket_t</class>
    <class kind="struct">ebisu_schannel_tls_t</class>
    <member kind="typedef">
      <type>struct ebisu_schannel_socket_t</type>
      <name>ebisu_schannel_socket_t</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a843245dd145c7210d297a099d38cdb59</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_schannel_tls_t</type>
      <name>ebisu_schannel_tls_t</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a4b85c5a53d04b052fb907846bca08ae2</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_schannel_tls_init_options</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a9f46b25b984bb923bf36372d579fdcc3</anchor>
      <arglist>(ebisu_schannel_tls_t *tls, const ebisu_tls_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_schannel_socket_init</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>af2bab7e538e399c8ac8c049326302e4c</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, unsigned int to_recv, unsigned int to_send)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_schannel_socket_set_connect_timeout</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a8046578a6e5f4aece44baa818cfa4ba4</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_schannel_socket_set_handshake_timeout</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>add625b10255e61e4b2fae570a24cb610</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_schannel_socket_set_setup</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a8d505fa782de54343206dfeb675190d8</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, ebisu_socket_setup_t setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_schannel_socket_init_options</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a324044fb8754b4edb0996254de02af8e</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, const ebisu_schannel_tls_t *tls, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_schannel_socket_set_verify</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a16c330826f114badbfea60c79ff13325</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, ebisu_tls_verify_t verify, const unsigned char *pin)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_schannel_socket_set_clock</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>abc316edc7cfd99ae6f132654e184b24e</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, ebisu_clock_t *clock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_schannel_socket_set_logger</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>aa3b8c7de20857678edb3db44fdee1c3c</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_schannel_socket_set_keepalive</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a9f148a8416becac0cd9987c5755dbfe6</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, unsigned int idle_s, unsigned int interval_s, unsigned int count)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_schannel_socket_set_nodelay</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a3d87d45f92a60a96e54695131e24ad66</anchor>
      <arglist>(ebisu_schannel_socket_t *sock, bool nodelay)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_schannel_socket_get_protocol</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>a461073d39731a7273217d93acc906a5f</anchor>
      <arglist>(const ebisu_schannel_socket_t *sock)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_schannel_socket_get_cipher</name>
      <anchorfile>ebisu__schannel_8h.html</anchorfile>
      <anchor>ae8069f0c938e7a6ca3d01b0404726036</anchor>
      <arglist>(const ebisu_schannel_socket_t *sock)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_win32.h</name>
    <path>win32/include/</path>
    <filename>ebisu__win32_8h.html</filename>
    <class kind="struct">ebisu_win32_lock_t</class>
    <class kind="struct">ebisu_win32_tcp_socket_t</class>
    <member kind="typedef">
      <type>struct ebisu_win32_lock_t</type>
      <name>ebisu_win32_lock_t</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>a7c637645697f264f1b8c632579c1267b</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_win32_tcp_socket_t</type>
      <name>ebisu_win32_tcp_socket_t</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>a45476d26cf5d65bd97298f9b64d660c6</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>ebisu_system_t *</type>
      <name>ebisu_win32_system</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>a8d84f62ef6dfdfc190453a04cb3b2045</anchor>
      <arglist>(void)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_win32_lock_init</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>ad16344b2401b105523a3f7a7958809de</anchor>
      <arglist>(ebisu_win32_lock_t *lock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_win32_tcp_socket_init</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>a556db7aedf778cd993354de03810f871</anchor>
      <arglist>(ebisu_win32_tcp_socket_t *sock, unsigned int to_recv, unsigned int to_send)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_win32_tcp_socket_set_connect_timeout</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>abc3d7ff8a5ae6faf8976216267263cfa</anchor>
      <arglist>(ebisu_win32_tcp_socket_t *sock, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_win32_tcp_socket_set_logger</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>a1193a9630da3ac3d570f71e547a5e673</anchor>
      <arglist>(ebisu_win32_tcp_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_win32_tcp_socket_set_keepalive</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>ac34d9f244e26a19dcb067fbf6d88e8e0</anchor>
      <arglist>(ebisu_win32_tcp_socket_t *sock, unsigned int idle_s, unsigned int interval_s, unsigned int count)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_win32_tcp_socket_set_nodelay</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>a6fa26c1cc41004598cc3f396efc08674</anchor>
      <arglist>(ebisu_win32_tcp_socket_t *sock, bool nodelay)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_win32_tcp_socket_set_setup</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>ac5a79d8c419f084ee56efa36403abffb</anchor>
      <arglist>(ebisu_win32_tcp_socket_t *sock, ebisu_socket_setup_t setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_win32_tcp_socket_init_options</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>ad1b3cf151d8b683bd769a9ff71f4f0eb</anchor>
      <arglist>(ebisu_win32_tcp_socket_t *sock, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_dns_t *</type>
      <name>ebisu_win32_dns</name>
      <anchorfile>ebisu__win32_8h.html</anchorfile>
      <anchor>afcf3ca4aa921959ba600bb9d9337d6b7</anchor>
      <arglist>(void)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_winhttp.h</name>
    <path>winhttp/include/</path>
    <filename>ebisu__winhttp_8h.html</filename>
    <class kind="struct">ebisu_winhttp_http_t</class>
    <member kind="typedef">
      <type>struct ebisu_winhttp_http_t</type>
      <name>ebisu_winhttp_http_t</name>
      <anchorfile>ebisu__winhttp_8h.html</anchorfile>
      <anchor>a9e0a47c638d1fe7d9ca74a0422fa6684</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_winhttp_http_init</name>
      <anchorfile>ebisu__winhttp_8h.html</anchorfile>
      <anchor>aa450dcfe49d9f62dce20eceeb15b31df</anchor>
      <arglist>(ebisu_winhttp_http_t *http, HINTERNET session)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_zephyr.h</name>
    <path>zephyr/include/</path>
    <filename>ebisu__zephyr_8h.html</filename>
    <class kind="struct">ebisu_zephyr_system_t</class>
    <class kind="struct">ebisu_zephyr_lock_t</class>
    <class kind="struct">ebisu_zephyr_tcp_socket_t</class>
    <class kind="struct">ebisu_zephyr_tls_t</class>
    <class kind="struct">ebisu_zephyr_tls_socket_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_ZEPHYR_TLS_MAX_SEC_TAGS</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>aedc0e4786c76d64409f93d360340f38d</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_ZEPHYR_TLS_VERIFY_CALLBACK</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a70aa7eb9dc461fc1e1543f41afbf1617</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_zephyr_system_t</type>
      <name>ebisu_zephyr_system_t</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a148cc7ad3feef152736291c2f9f24d87</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_zephyr_lock_t</type>
      <name>ebisu_zephyr_lock_t</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>ae495e89d8bd1784dd61a31a5fcb35691</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_zephyr_tcp_socket_t</type>
      <name>ebisu_zephyr_tcp_socket_t</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a4c91b0596e475a061a7ae40e38a80051</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_zephyr_tls_t</type>
      <name>ebisu_zephyr_tls_t</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>aa2fbf7147f09b78ffcde260e96e70baa</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_zephyr_tls_socket_t</type>
      <name>ebisu_zephyr_tls_socket_t</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a9fefc6a2a45c9b108306af55126e6593</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_system_init</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>ace6ad47d4518859fb9b966509b105afd</anchor>
      <arglist>(ebisu_zephyr_system_t *system, size_t stack_size, int priority)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_system_set_clock</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>acdbf1c825cd760ff9997399298d41b20</anchor>
      <arglist>(ebisu_zephyr_system_t *system, ebisu_clock_t *clock)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_zephyr_lock_init</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a12ec46152e960589aa8860f66bf52070</anchor>
      <arglist>(ebisu_zephyr_lock_t *lock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_lock_destroy</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>ae76ff200195b95385b282693669beb47</anchor>
      <arglist>(ebisu_zephyr_lock_t *lock)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_logger_t *</type>
      <name>ebisu_zephyr_logger</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>aff689cd674141cc6ed13b668e9da069b</anchor>
      <arglist>(void)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tcp_socket_init</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>ae5dda79235f4c03a489078ef7ff67a93</anchor>
      <arglist>(ebisu_zephyr_tcp_socket_t *sock, unsigned int to_recv, unsigned int to_send)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tcp_socket_set_connect_timeout</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a89997710bb17b56a7a1c9f4d65b4aac0</anchor>
      <arglist>(ebisu_zephyr_tcp_socket_t *sock, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tcp_socket_set_logger</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a11030d0659629169c62728c4ffb19113</anchor>
      <arglist>(ebisu_zephyr_tcp_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tcp_socket_set_keepalive</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>aac0c64930ecbfb09f038f7669a0747f8</anchor>
      <arglist>(ebisu_zephyr_tcp_socket_t *sock, unsigned int idle_s, unsigned int interval_s, unsigned int count)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tcp_socket_set_nodelay</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a32429a06d09639e95949b676513992aa</anchor>
      <arglist>(ebisu_zephyr_tcp_socket_t *sock, bool nodelay)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tcp_socket_set_setup</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>aadac3180ad37df0ade2e2b6343bd53bc</anchor>
      <arglist>(ebisu_zephyr_tcp_socket_t *sock, ebisu_socket_setup_t setup, void *userdata)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_zephyr_tcp_socket_init_options</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>adc566abcb7df7aac89a465e94abf4038</anchor>
      <arglist>(ebisu_zephyr_tcp_socket_t *sock, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_zephyr_tls_init</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a261407af378dbb9b007ceb4c18ddeebd</anchor>
      <arglist>(ebisu_zephyr_tls_t *tls, const sec_tag_t *sec_tags, size_t count)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_zephyr_tls_set_verify</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>abf53642d0a71a8e68cb622fd7401eba3</anchor>
      <arglist>(ebisu_zephyr_tls_t *tls, ebisu_tls_verify_t verify, const unsigned char *pin)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_zephyr_tls_set_clock</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>afdde95c385669408dbe166da652ad4d4</anchor>
      <arglist>(ebisu_zephyr_tls_t *tls, ebisu_clock_t *clock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tls_set_session_resume</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>afc83fb60cc30e55b98bb309a5b638505</anchor>
      <arglist>(ebisu_zephyr_tls_t *tls, bool resume)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_zephyr_tls_init_options</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a9d2f3008d44e9fa7ee0962a34727912e</anchor>
      <arglist>(ebisu_zephyr_tls_t *tls, const ebisu_tls_options_t *options, int *out_error)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tls_free</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>abc5ccea3a94bcca892ccb89e4a4fc405</anchor>
      <arglist>(ebisu_zephyr_tls_t *tls)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tls_socket_init</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>ad82534fdb38767fd293352c9a7708c03</anchor>
      <arglist>(ebisu_zephyr_tls_socket_t *sock, const ebisu_zephyr_tls_t *tls, unsigned int to_recv, unsigned int to_send)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_zephyr_tls_socket_init_options</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>ace3d70b89f3aed9acdc7ad1af8821ca1</anchor>
      <arglist>(ebisu_zephyr_tls_socket_t *sock, const ebisu_zephyr_tls_t *tls, const ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_tls_socket_set_logger</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>ac639dd2b005e294fd0c79567c2d67a92</anchor>
      <arglist>(ebisu_zephyr_tls_socket_t *sock, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_zephyr_tls_socket_get_protocol</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>aae6fcd65c5a1606916c1720b6d7e8e35</anchor>
      <arglist>(const ebisu_zephyr_tls_socket_t *sock)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_zephyr_tls_socket_get_cipher</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a84b21d302c94e2a11346805eefa21cf9</anchor>
      <arglist>(const ebisu_zephyr_tls_socket_t *sock)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_dns_t *</type>
      <name>ebisu_zephyr_dns</name>
      <anchorfile>ebisu__zephyr_8h.html</anchorfile>
      <anchor>a87cd9696e3dc52270bdd0884884eeeaf</anchor>
      <arglist>(void)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_zephyr_http.h</name>
    <path>zephyr/include/</path>
    <filename>ebisu__zephyr__http_8h.html</filename>
    <includes id="ebisu__zephyr_8h" name="ebisu_zephyr.h" local="no" import="no" module="no" objc="no">ebisu_zephyr.h</includes>
    <class kind="struct">ebisu_zephyr_http_t</class>
    <member kind="typedef">
      <type>struct ebisu_zephyr_http_t</type>
      <name>ebisu_zephyr_http_t</name>
      <anchorfile>ebisu__zephyr__http_8h.html</anchorfile>
      <anchor>a44c9d6065d104ab72fd83613376a683c</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_http_init</name>
      <anchorfile>ebisu__zephyr__http_8h.html</anchorfile>
      <anchor>ae31ef50ff531c5c218abf7128ef8122d</anchor>
      <arglist>(ebisu_zephyr_http_t *http, const ebisu_zephyr_tls_t *tls, char *buffer, size_t buffer_size, char *header, size_t header_size)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_http_set_connect_timeout</name>
      <anchorfile>ebisu__zephyr__http_8h.html</anchorfile>
      <anchor>a805494d1c02684df7f99886ec2817573</anchor>
      <arglist>(ebisu_zephyr_http_t *http, unsigned int seconds)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_http_set_logger</name>
      <anchorfile>ebisu__zephyr__http_8h.html</anchorfile>
      <anchor>a9d5c3ea0a32ef24e9917040d576e59b4</anchor>
      <arglist>(ebisu_zephyr_http_t *http, ebisu_logger_t *logger)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_http_close</name>
      <anchorfile>ebisu__zephyr__http_8h.html</anchorfile>
      <anchor>a236237cd54e522b3b5664f45a5f13ddb</anchor>
      <arglist>(ebisu_zephyr_http_t *http)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_zephyr_mqtt.h</name>
    <path>zephyr/include/</path>
    <filename>ebisu__zephyr__mqtt_8h.html</filename>
    <includes id="ebisu__zephyr_8h" name="ebisu_zephyr.h" local="no" import="no" module="no" objc="no">ebisu_zephyr.h</includes>
    <class kind="struct">ebisu_zephyr_mqtt_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_ZEPHYR_MQTT_MAX_SUBSCRIPTIONS</name>
      <anchorfile>ebisu__zephyr__mqtt_8h.html</anchorfile>
      <anchor>a76de58b68f7f14b7b70f4d486436e568</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_zephyr_mqtt_t</type>
      <name>ebisu_zephyr_mqtt_t</name>
      <anchorfile>ebisu__zephyr__mqtt_8h.html</anchorfile>
      <anchor>acad0a411ad96dd83d4fc4250f69519a2</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_mqtt_init</name>
      <anchorfile>ebisu__zephyr__mqtt_8h.html</anchorfile>
      <anchor>a8c15b6059848734e54e3d39f18c92fdc</anchor>
      <arglist>(ebisu_zephyr_mqtt_t *mqtt, const ebisu_zephyr_tls_t *tls, uint8_t *rx, size_t rx_size, uint8_t *tx, size_t tx_size, char *message, size_t message_size)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_mqtt_set_timeouts</name>
      <anchorfile>ebisu__zephyr__mqtt_8h.html</anchorfile>
      <anchor>ae0fedb8f2cf8eb4010209bacca8a9195</anchor>
      <arglist>(ebisu_zephyr_mqtt_t *mqtt, unsigned int to_recv, unsigned int to_send, unsigned int to_connect)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_zephyr_mqtt_set_logger</name>
      <anchorfile>ebisu__zephyr__mqtt_8h.html</anchorfile>
      <anchor>acc67ced5b1df41dd12193676ec71278e</anchor>
      <arglist>(ebisu_zephyr_mqtt_t *mqtt, ebisu_logger_t *logger)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_curl_http_t</name>
    <filename>structebisu__curl__http__t.html</filename>
    <member kind="variable">
      <type>ebisu_http_t</type>
      <name>base</name>
      <anchorfile>structebisu__curl__http__t.html</anchorfile>
      <anchor>aa615c0fadd1f66fc5f85382b13704f1d</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_dns_probe_socket_t</name>
    <filename>structebisu__dns__probe__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__dns__probe__socket__t.html</anchorfile>
      <anchor>a4b59711f8e98c0aaa5f53a61c485aeac</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_dns_server_t</name>
    <filename>structebisu__dns__server__t.html</filename>
    <member kind="variable">
      <type>const char *</type>
      <name>address</name>
      <anchorfile>structebisu__dns__server__t.html</anchorfile>
      <anchor>a5c057c86f7efef4f0ced2a837f6394ed</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint16_t</type>
      <name>port</name>
      <anchorfile>structebisu__dns__server__t.html</anchorfile>
      <anchor>a1933ddc8051925af2248dc370517f88a</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_file_logger_t</name>
    <filename>structebisu__file__logger__t.html</filename>
    <member kind="variable">
      <type>ebisu_logger_t</type>
      <name>base</name>
      <anchorfile>structebisu__file__logger__t.html</anchorfile>
      <anchor>ac4fef781f3cc6e416b705b32f150368c</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_freertos_lock_t</name>
    <filename>structebisu__freertos__lock__t.html</filename>
    <member kind="variable">
      <type>ebisu_lock_t</type>
      <name>base</name>
      <anchorfile>structebisu__freertos__lock__t.html</anchorfile>
      <anchor>a017427891531d58a5bd74caeee7b1b25</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_freertos_system_t</name>
    <filename>structebisu__freertos__system__t.html</filename>
    <member kind="variable">
      <type>ebisu_system_t</type>
      <name>base</name>
      <anchorfile>structebisu__freertos__system__t.html</anchorfile>
      <anchor>a549e7f1155eb676165b93500e2c66397</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_freertos_tcp_socket_t</name>
    <filename>structebisu__freertos__tcp__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__freertos__tcp__socket__t.html</anchorfile>
      <anchor>a3c948e20eaab88948cdf3ac22741fe33</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_lwip_tcp_socket_t</name>
    <filename>structebisu__lwip__tcp__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__lwip__tcp__socket__t.html</anchorfile>
      <anchor>a7b7178e74cb5cb16b1cb130ac840dbc5</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_mbedtls_socket_t</name>
    <filename>structebisu__mbedtls__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__mbedtls__socket__t.html</anchorfile>
      <anchor>a6cbf4a51e723d4380e00db08a9572a14</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_mbedtls_tls_t</name>
    <filename>structebisu__mbedtls__tls__t.html</filename>
  </compound>
  <compound kind="struct">
    <name>ebisu_mosquitto_mqtt_t</name>
    <filename>structebisu__mosquitto__mqtt__t.html</filename>
    <member kind="variable">
      <type>ebisu_mqtt_t</type>
      <name>base</name>
      <anchorfile>structebisu__mosquitto__mqtt__t.html</anchorfile>
      <anchor>a2bdaeab4dc1a376cb9581da8562672ee</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_openssl_socket_t</name>
    <filename>structebisu__openssl__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__openssl__socket__t.html</anchorfile>
      <anchor>a0525a6b30d917271238a685b221b9739</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_openssl_tls_t</name>
    <filename>structebisu__openssl__tls__t.html</filename>
  </compound>
  <compound kind="struct">
    <name>ebisu_platform_tls_socket_t</name>
    <filename>structebisu__platform__tls__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_openssl_socket_t</type>
      <name>tls</name>
      <anchorfile>structebisu__platform__tls__socket__t.html</anchorfile>
      <anchor>ae5106dea8c1057d60027a216afbdf7ad</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_polarssl_socket_t</name>
    <filename>structebisu__polarssl__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__polarssl__socket__t.html</anchorfile>
      <anchor>aca14780d140bf3f0c349b2414f5f728f</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_polarssl_tls_t</name>
    <filename>structebisu__polarssl__tls__t.html</filename>
  </compound>
  <compound kind="struct">
    <name>ebisu_posix_lock_t</name>
    <filename>structebisu__posix__lock__t.html</filename>
    <member kind="variable">
      <type>ebisu_lock_t</type>
      <name>base</name>
      <anchorfile>structebisu__posix__lock__t.html</anchorfile>
      <anchor>a77630c857724e99e3bd71960e6101b13</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_posix_tcp_socket_t</name>
    <filename>structebisu__posix__tcp__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__posix__tcp__socket__t.html</anchorfile>
      <anchor>a1040d747192513d3b9bf1aca9a5ca0e8</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_schannel_socket_t</name>
    <filename>structebisu__schannel__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__schannel__socket__t.html</anchorfile>
      <anchor>a06ab23d1096e9ab16290eb3c5bafbe9e</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_schannel_tls_t</name>
    <filename>structebisu__schannel__tls__t.html</filename>
  </compound>
  <compound kind="struct">
    <name>ebisu_stdio_logger_t</name>
    <filename>structebisu__stdio__logger__t.html</filename>
    <member kind="variable">
      <type>ebisu_logger_t</type>
      <name>base</name>
      <anchorfile>structebisu__stdio__logger__t.html</anchorfile>
      <anchor>ab53f7d6c3e80be9047ca8c127a68ec3d</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_syslog_logger_t</name>
    <filename>structebisu__syslog__logger__t.html</filename>
    <member kind="variable">
      <type>ebisu_logger_t</type>
      <name>base</name>
      <anchorfile>structebisu__syslog__logger__t.html</anchorfile>
      <anchor>afebe379049627544e5a07a6f997032ea</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_syslog_udp_logger_t</name>
    <filename>structebisu__syslog__udp__logger__t.html</filename>
    <member kind="variable">
      <type>ebisu_logger_t</type>
      <name>base</name>
      <anchorfile>structebisu__syslog__udp__logger__t.html</anchorfile>
      <anchor>af01cf9adb005c948bc875059ab9ea771</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_win32_lock_t</name>
    <filename>structebisu__win32__lock__t.html</filename>
    <member kind="variable">
      <type>ebisu_lock_t</type>
      <name>base</name>
      <anchorfile>structebisu__win32__lock__t.html</anchorfile>
      <anchor>aa14f0b279bf832d647bc9a080cb2d897</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_win32_tcp_socket_t</name>
    <filename>structebisu__win32__tcp__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__win32__tcp__socket__t.html</anchorfile>
      <anchor>a7cca05bd1fe58ab71349699992f1bcda</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_winhttp_http_t</name>
    <filename>structebisu__winhttp__http__t.html</filename>
    <member kind="variable">
      <type>ebisu_http_t</type>
      <name>base</name>
      <anchorfile>structebisu__winhttp__http__t.html</anchorfile>
      <anchor>a42fea02aafb997e88f035c00ad62060d</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_zephyr_http_t</name>
    <filename>structebisu__zephyr__http__t.html</filename>
    <member kind="variable">
      <type>ebisu_http_t</type>
      <name>base</name>
      <anchorfile>structebisu__zephyr__http__t.html</anchorfile>
      <anchor>a52ad6afdcd5fb54b1c1c9a8f67ab5e3d</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_zephyr_lock_t</name>
    <filename>structebisu__zephyr__lock__t.html</filename>
    <member kind="variable">
      <type>ebisu_lock_t</type>
      <name>base</name>
      <anchorfile>structebisu__zephyr__lock__t.html</anchorfile>
      <anchor>ac2a070f5e411c2bde42d65cb252f493d</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_zephyr_mqtt_t</name>
    <filename>structebisu__zephyr__mqtt__t.html</filename>
    <member kind="variable">
      <type>ebisu_mqtt_t</type>
      <name>base</name>
      <anchorfile>structebisu__zephyr__mqtt__t.html</anchorfile>
      <anchor>a819ea8cd58d14150eee8c34fa6727571</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_zephyr_system_t</name>
    <filename>structebisu__zephyr__system__t.html</filename>
    <member kind="variable">
      <type>ebisu_system_t</type>
      <name>base</name>
      <anchorfile>structebisu__zephyr__system__t.html</anchorfile>
      <anchor>a0d90f8d120a20344e42f8e01dc034727</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_zephyr_tcp_socket_t</name>
    <filename>structebisu__zephyr__tcp__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__zephyr__tcp__socket__t.html</anchorfile>
      <anchor>a075275afdf6d533ba77671be31870b20</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_zephyr_tls_socket_t</name>
    <filename>structebisu__zephyr__tls__socket__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_t</type>
      <name>base</name>
      <anchorfile>structebisu__zephyr__tls__socket__t.html</anchorfile>
      <anchor>a149ac60e44b4d88b05c01625072905fc</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_zephyr_tls_t</name>
    <filename>structebisu__zephyr__tls__t.html</filename>
  </compound>
  <compound kind="page">
    <name>index</name>
    <title>platform</title>
    <filename>index.html</filename>
    <docanchor file="index.html" title="platform">platform_readme</docanchor>
    <docanchor file="index.html">esp_idf</docanchor>
    <docanchor file="index.html">zephyr</docanchor>
    <docanchor file="index.html">socket_on_its_own</docanchor>
    <docanchor file="index.html">platform_socket</docanchor>
  </compound>
</tagfile>
