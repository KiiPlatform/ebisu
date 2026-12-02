<?xml version='1.0' encoding='UTF-8' standalone='yes' ?>
<tagfile doxygen_version="1.15.0">
  <compound kind="file">
    <name>ebisu_clock.h</name>
    <path>include/</path>
    <filename>ebisu__clock_8h.html</filename>
    <class kind="struct">ebisu_clock_ops_t</class>
    <class kind="struct">ebisu_clock_t</class>
    <member kind="typedef">
      <type>struct ebisu_clock_t</type>
      <name>ebisu_clock_t</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a01e37dc83e0abae84e96c4912fa1f687</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_clock_ops_t</type>
      <name>ebisu_clock_ops_t</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a452b1eaed035b624851dc7aa341bc367</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_validity_t</type>
      <name>ebisu_validity_t</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a1cbb339f4419d4fe901d9ca09fa70573</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_validity_t</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a47f1e6284ca7728f3288cd6e117ad21f</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_VALIDITY_OK</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a47f1e6284ca7728f3288cd6e117ad21fa98ee80daf2d7954ad5c8fadb2f3076b3</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_VALIDITY_EXPIRED</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a47f1e6284ca7728f3288cd6e117ad21faf5b66643f3b20a24140cfba2247cfe90</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_VALIDITY_NOT_YET_VALID</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a47f1e6284ca7728f3288cd6e117ad21fac5f12e616a91de19f45ef0cb95a27344</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_clock_get_time</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a45709ee63c0559d9f29e5c199e1085bc</anchor>
      <arglist>(ebisu_clock_t *clock, int64_t *out_now)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_clock_forget_time</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>aa00ab1f7611766edb574494ca947f07d</anchor>
      <arglist>(ebisu_clock_t *clock)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_validity_t</type>
      <name>ebisu_clock_check_validity</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a5a05722564b0b889afc6c506ecc73435</anchor>
      <arglist>(ebisu_clock_t *clock, int64_t not_before, int64_t not_after)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_clock_from_system_time</name>
      <anchorfile>ebisu__clock_8h.html</anchorfile>
      <anchor>a7d254302e4d26bb3afd519d210bb23a7</anchor>
      <arglist>(int64_t seconds, int64_t *out_now)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_dns.h</name>
    <path>include/</path>
    <filename>ebisu__dns_8h.html</filename>
    <includes id="ebisu__object_8h" name="ebisu_object.h" local="yes" import="no" module="no" objc="no">ebisu_object.h</includes>
    <class kind="struct">ebisu_dns_addr_t</class>
    <class kind="struct">ebisu_dns_ops_t</class>
    <class kind="struct">ebisu_dns_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_DNS_IPV4</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>ad9fa105d83d8653c58b2ca76e0a20d4b</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_DNS_IPV6</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>ab1dc26625841e20ac096f844bbb104fe</anchor>
      <arglist></arglist>
    </member>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_DNS_ADDRESS_TEXT_SIZE</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>ad6df07d4f841b3d6006ceea467916a81</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_dns_addr_t</type>
      <name>ebisu_dns_addr_t</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>a414bb349131bfb675aa75675a81f30c1</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_dns_asked_t</type>
      <name>ebisu_dns_asked_t</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>a8aafac37613869c62b8c33b51ff3a546</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>bool(*</type>
      <name>ebisu_dns_is_answer_t</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>a8ce76d38dcf2433d22f2e5d9970aac8d</anchor>
      <arglist>)(const unsigned char *datagram, size_t length, void *userdata)</arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_dns_t</type>
      <name>ebisu_dns_t</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>a088aac53486051a7aea74c072aa49313</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_dns_ops_t</type>
      <name>ebisu_dns_ops_t</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>a323a4c44ddb29d2979a24b32e12c38bd</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_dns_asked_t</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>ab43ed998fc218495871e0f3198e4447c</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_DNS_ASKED_ANSWERED</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>ab43ed998fc218495871e0f3198e4447ca8e4fee5bd0a22b532d44bef710c4fa21</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_DNS_ASKED_TIMEOUT</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>ab43ed998fc218495871e0f3198e4447cab240b104d1c799679c7f70718e224f6d</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_DNS_ASKED_REFUSED</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>ab43ed998fc218495871e0f3198e4447ca0ede97be831d0870df1646f9429fe736</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_DNS_ASKED_FAILED</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>ab43ed998fc218495871e0f3198e4447cad172f9d529a0e4819cd8fed361c2b286</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_dns_parse_address</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>ace1921f430918238e6b26415230c8949</anchor>
      <arglist>(ebisu_dns_t *dns, const char *s, size_t length, uint16_t port, bool keep_bad_scope, ebisu_dns_addr_t *out)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_dns_format_address</name>
      <anchorfile>ebisu__dns_8h.html</anchorfile>
      <anchor>a9f397eef10cb82cabb9b01a5e0e84914</anchor>
      <arglist>(ebisu_dns_t *dns, const ebisu_dns_addr_t *addr, char *out, size_t size)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_http.h</name>
    <path>include/</path>
    <filename>ebisu__http_8h.html</filename>
    <includes id="ebisu__object_8h" name="ebisu_object.h" local="yes" import="no" module="no" objc="no">ebisu_object.h</includes>
    <includes id="ebisu__socket_8h" name="ebisu_socket.h" local="yes" import="no" module="no" objc="no">ebisu_socket.h</includes>
    <class kind="struct">ebisu_http_request_t</class>
    <class kind="struct">ebisu_http_handler_t</class>
    <class kind="struct">ebisu_http_response_t</class>
    <class kind="struct">ebisu_http_ops_t</class>
    <class kind="struct">ebisu_http_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_HTTP_BODY_LENGTH_UNKNOWN</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>af4e7f2ea255849fc4b8f9f5fe7c136da</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_http_code_t</type>
      <name>ebisu_http_code_t</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a1d8ed0fef9a47eb8211bee6a54e3a5ff</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_http_request_t</type>
      <name>ebisu_http_request_t</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a63cbdd0f1b2b42bd3e4fca8d1c29a1f7</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_http_handler_t</type>
      <name>ebisu_http_handler_t</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a6f133f12f9ae0225da7f46b7d97283fa</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_http_response_t</type>
      <name>ebisu_http_response_t</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a83eb3f0ed01f14fcabb33810bc3fb419</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_http_t</type>
      <name>ebisu_http_t</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a9dc3a4114899ed7942709634d62684e6</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_http_ops_t</type>
      <name>ebisu_http_ops_t</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a5cc7dfdeac7b2a2416dcbc8d04628004</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_http_code_t</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4ac</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_OK</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4acaa7f5d8737db4852fee97e87983814e9b</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_FAIL</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4acaa63534d7833241983ac3370abbb9bd60</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_CONNECT</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4aca1c82778338d07c4ec004a5ef3b89d368</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_SEND</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4aca04140f9302b35ac8671f13e649257d53</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_RECV</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4acaba601b44727888262873daf508cbac9d</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_TIMEOUT</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4acaeb96907c2d1f913d176ba3240ae2f114</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_INVALID_RESPONSE</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4acaa2781b6a05a4783f9ece798132403d90</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_TOO_LARGE_DATA</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4acaf2f52284db6975bc20402127f25aef35</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_ALLOCATION</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4aca2e40964ae1c6cdf03bf7e19f597f0390</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_READ_CALLBACK</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4aca079ebdd6b045dac98bca43e66f102edf</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_HEADER_CALLBACK</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4acaa1c05225f6c633749e3b7d7a6085c530</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_BODY_CALLBACK</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4aca349396e308a05bcbc6f4626ec60fde2b</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_HTTP_ERR_CANCELLED</name>
      <anchorfile>ebisu__http_8h.html</anchorfile>
      <anchor>a343f8c8bab8655aedac947717f2ba4acabcbc638a9e28040c0aa3b0817b233220</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_http_date.h</name>
    <path>include/</path>
    <filename>ebisu__http__date_8h.html</filename>
    <class kind="struct">ebisu_http_date_t</class>
    <member kind="typedef">
      <type>struct ebisu_http_date_t</type>
      <name>ebisu_http_date_t</name>
      <anchorfile>ebisu__http__date_8h.html</anchorfile>
      <anchor>a0d2fee3420af3d24e1ba3997f1420bc3</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_http_date_init</name>
      <anchorfile>ebisu__http__date_8h.html</anchorfile>
      <anchor>acaf2629d3bca43b1d36dc7fb7709a703</anchor>
      <arglist>(ebisu_http_date_t *date)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_http_date_reset</name>
      <anchorfile>ebisu__http__date_8h.html</anchorfile>
      <anchor>a375779e6b5d1541277b92e9a94af9451</anchor>
      <arglist>(ebisu_http_date_t *date)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_http_date_header</name>
      <anchorfile>ebisu__http__date_8h.html</anchorfile>
      <anchor>aa63b28fe7ddcc163bb3ec703beee2d76</anchor>
      <arglist>(ebisu_http_date_t *date, const char *line, size_t line_len)</arglist>
    </member>
    <member kind="function">
      <type>int64_t</type>
      <name>ebisu_http_date_get</name>
      <anchorfile>ebisu__http__date_8h.html</anchorfile>
      <anchor>a368db7524a607af9dfbe6b46e6a62a6b</anchor>
      <arglist>(const ebisu_http_date_t *date)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_log.h</name>
    <path>include/</path>
    <filename>ebisu__log_8h.html</filename>
    <includes id="ebisu__system_8h" name="ebisu_system.h" local="yes" import="no" module="no" objc="no">ebisu_system.h</includes>
    <class kind="struct">ebisu_logger_ops_t</class>
    <class kind="struct">ebisu_logger_t</class>
    <class kind="struct">ebisu_log_fanout_t</class>
    <class kind="struct">ebisu_log_level_filter_t</class>
    <class kind="struct">ebisu_log_slot_t</class>
    <member kind="typedef">
      <type>enum ebisu_log_level_t</type>
      <name>ebisu_log_level_t</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a1e989cf944c554850be22c00495c28b6</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_logger_t</type>
      <name>ebisu_logger_t</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a94ac6ad513e2d836f9bbe0366ea47b44</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_logger_ops_t</type>
      <name>ebisu_logger_ops_t</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a6a4379602c0457f39fa3a4eef936cc32</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_log_fanout_t</type>
      <name>ebisu_log_fanout_t</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a9dd37a633c3f347ef4cab58eeb55f93b</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_log_level_filter_t</type>
      <name>ebisu_log_level_filter_t</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a5aac9e1841103bcd403a4865d7ee36c9</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_log_slot_t</type>
      <name>ebisu_log_slot_t</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>ad68b71752ccb0e2a6b705c072ecc3165</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_log_level_t</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a42e3fb546ca916214c4afd79eddce535</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_LOG_ERROR</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a42e3fb546ca916214c4afd79eddce535a9f54b49b57b006ccef48132d4180ba07</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_LOG_WARNING</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a42e3fb546ca916214c4afd79eddce535a2ed83f71fe32b50977e89849e8edd219</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_LOG_INFO</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a42e3fb546ca916214c4afd79eddce535ababfb518b73f6be08d795ad16c9b36aa</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_LOG_DEBUG</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a42e3fb546ca916214c4afd79eddce535a72cb7f90a0acc64fa2d563cefea16a7a</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_log</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a221be842a08c6b23d5083d8dad9ac203</anchor>
      <arglist>(ebisu_logger_t *logger, ebisu_log_level_t level, const char *fmt,...)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_log_fanout_init</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a4ee7810e4c2a3c1949e7fa1c969ffa4f</anchor>
      <arglist>(ebisu_log_fanout_t *fanout, ebisu_logger_t *const *loggers, size_t count)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_log_level_parse</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>ad572d7af06c4d98c1a60c0bc71e43197</anchor>
      <arglist>(const char *name, ebisu_log_level_t *out)</arglist>
    </member>
    <member kind="function">
      <type>const char *</type>
      <name>ebisu_log_level_name</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a4df11bd2caba0ba03ff32dc6f5d1c4b8</anchor>
      <arglist>(ebisu_log_level_t level)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_log_level_filter_init</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>ad0dc3983617af9f298d9413c6f23b650</anchor>
      <arglist>(ebisu_log_level_filter_t *filter, ebisu_logger_t *target, ebisu_log_level_t level, ebisu_lock_t *lock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_log_level_filter_set_level</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>aad9217cfd82d34099426c416a62e886f</anchor>
      <arglist>(ebisu_log_level_filter_t *filter, ebisu_log_level_t level)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_log_level_t</type>
      <name>ebisu_log_level_filter_level</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>ad4f43caf1dda0f2fd7df5bdf2710b1d7</anchor>
      <arglist>(ebisu_log_level_filter_t *filter)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_log_slot_init</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>af593bd95317e340b8308c220fbe03149</anchor>
      <arglist>(ebisu_log_slot_t *slot, ebisu_lock_t *lock)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_logger_t *</type>
      <name>ebisu_log_slot_set</name>
      <anchorfile>ebisu__log_8h.html</anchorfile>
      <anchor>a919115858d3c97cc69ce1a158f900766</anchor>
      <arglist>(ebisu_log_slot_t *slot, ebisu_logger_t *target)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_mem.h</name>
    <path>include/</path>
    <filename>ebisu__mem_8h.html</filename>
    <member kind="function">
      <type>void</type>
      <name>ebisu_secure_zero</name>
      <anchorfile>ebisu__mem_8h.html</anchorfile>
      <anchor>a32244a5750a1713af5af8a0a3465b5f9</anchor>
      <arglist>(void *p, size_t n)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_mqtt.h</name>
    <path>include/</path>
    <filename>ebisu__mqtt_8h.html</filename>
    <includes id="ebisu__object_8h" name="ebisu_object.h" local="yes" import="no" module="no" objc="no">ebisu_object.h</includes>
    <includes id="ebisu__socket_8h" name="ebisu_socket.h" local="yes" import="no" module="no" objc="no">ebisu_socket.h</includes>
    <class kind="struct">ebisu_mqtt_message_t</class>
    <class kind="struct">ebisu_mqtt_connect_t</class>
    <class kind="struct">ebisu_mqtt_subscription_t</class>
    <class kind="struct">ebisu_mqtt_handler_t</class>
    <class kind="struct">ebisu_mqtt_status_t</class>
    <class kind="struct">ebisu_mqtt_ops_t</class>
    <class kind="struct">ebisu_mqtt_t</class>
    <member kind="typedef">
      <type>enum ebisu_mqtt_code_t</type>
      <name>ebisu_mqtt_code_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad6a69621dbebdadc7cb46fd7c0b6f496</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_mqtt_version_t</type>
      <name>ebisu_mqtt_version_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>a8390fd5eba14036f23de95876e663fc4</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mqtt_message_t</type>
      <name>ebisu_mqtt_message_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>a1d39cc9643a861d14d1441f5eaeac3e9</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mqtt_connect_t</type>
      <name>ebisu_mqtt_connect_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad02419af3fb54552a47fdfb98d67ef36</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mqtt_subscription_t</type>
      <name>ebisu_mqtt_subscription_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ab039b9e5fa6f7b8c5a77bff26bc20a01</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mqtt_handler_t</type>
      <name>ebisu_mqtt_handler_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ab65be7452d472d74d057de446f2dd9d0</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mqtt_status_t</type>
      <name>ebisu_mqtt_status_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>a5db22c9ab5d5c5cca7499e43578a04a6</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mqtt_t</type>
      <name>ebisu_mqtt_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>a61b12ccd2d517a5e0ce037e7ce01f99d</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_mqtt_ops_t</type>
      <name>ebisu_mqtt_ops_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ab91dbc2f0bb8ad1869aa694ff39c4582</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_mqtt_code_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646b</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_OK</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646bab1b775a17d145456f570a497991f403a</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_FAIL</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646ba939c85f0737fc639c77c9d34eb9c89c0</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_TOO_LARGE_DATA</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646ba10c535c4b97df47477d81fcceccd3a01</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_CONNECT</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646ba07ec02ca2a2a0547c015443f43c8b6a7</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_REFUSED</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646ba28bed1996b869112f2eda7d8e58a4724</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_SEND</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646ba6472db1608f9ed6d182120e01c7c3db9</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_RECV</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646bab292a52161a868eb60ca719b88a97d83</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_CLOSED</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646ba0886bf72105127d69cb97f973a6faa3e</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_PING_TIMEOUT</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646baccc9d95d2fde05dd2e37df0643763b75</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_PROTOCOL</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646ba61b018dda272823114c8373391580c45</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_MALFORMED</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646ba5aebece9534066a7d966fc90d9a61c22</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_ERR_ALLOCATION</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ad8e563733dd111a9b90683270a90646ba9e5f2934ab9f6805ea22526ed82755df</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_mqtt_version_t</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ade9960678283efae9e19c76c5d94e584</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_VERSION_3_1</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ade9960678283efae9e19c76c5d94e584aceed0f30a8944399e7814ce5298c0328</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_MQTT_VERSION_3_1_1</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ade9960678283efae9e19c76c5d94e584aaeb14236b05f8304d1270a3362dd1d7e</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_mqtt_is_topic_name</name>
      <anchorfile>ebisu__mqtt_8h.html</anchorfile>
      <anchor>ac9adc0b0a839f84736bf8ab82e79f7bd</anchor>
      <arglist>(const char *topic, size_t length)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_object.h</name>
    <path>include/</path>
    <filename>ebisu__object_8h.html</filename>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_CONTAINER_OF</name>
      <anchorfile>ebisu__object_8h.html</anchorfile>
      <anchor>a5e7fdb772cc16ee485b366e1618a7136</anchor>
      <arglist>(ptr, type, member)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_retry.h</name>
    <path>include/</path>
    <filename>ebisu__retry_8h.html</filename>
    <member kind="function">
      <type>uint32_t</type>
      <name>ebisu_retry_seed</name>
      <anchorfile>ebisu__retry_8h.html</anchorfile>
      <anchor>a44432e8b7b28b390b3b90c4f8ddf03a0</anchor>
      <arglist>(const char *id)</arglist>
    </member>
    <member kind="function">
      <type>uint32_t</type>
      <name>ebisu_retry_spread</name>
      <anchorfile>ebisu__retry_8h.html</anchorfile>
      <anchor>a4f2f9065a6948f25024f04b7ccff954b</anchor>
      <arglist>(uint32_t wait, uint32_t seed)</arglist>
    </member>
    <member kind="function">
      <type>uint32_t</type>
      <name>ebisu_retry_wait</name>
      <anchorfile>ebisu__retry_8h.html</anchorfile>
      <anchor>a2636ddd6a6178a7f48cddc7317d5a070</anchor>
      <arglist>(uint32_t first, uint32_t max, uint32_t n, uint32_t seed)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_server_clock.h</name>
    <path>include/</path>
    <filename>ebisu__server__clock_8h.html</filename>
    <includes id="ebisu__clock_8h" name="ebisu_clock.h" local="yes" import="no" module="no" objc="no">ebisu_clock.h</includes>
    <includes id="ebisu__system_8h" name="ebisu_system.h" local="yes" import="no" module="no" objc="no">ebisu_system.h</includes>
    <class kind="struct">ebisu_server_clock_t</class>
    <member kind="typedef">
      <type>struct ebisu_server_clock_t</type>
      <name>ebisu_server_clock_t</name>
      <anchorfile>ebisu__server__clock_8h.html</anchorfile>
      <anchor>a8db4c298b31d3be1aaf831726950c5c9</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_server_clock_init</name>
      <anchorfile>ebisu__server__clock_8h.html</anchorfile>
      <anchor>aa287984b59fee9ac0cc46e7574b2acca</anchor>
      <arglist>(ebisu_server_clock_t *clock, ebisu_system_t *system)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_server_clock_set_lock</name>
      <anchorfile>ebisu__server__clock_8h.html</anchorfile>
      <anchor>a5505c829296480a5169e4407dc140afb</anchor>
      <arglist>(ebisu_server_clock_t *clock, ebisu_lock_t *lock)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_server_clock_set_floor</name>
      <anchorfile>ebisu__server__clock_8h.html</anchorfile>
      <anchor>ab3cebbcf44b065d040573e112741d0fd</anchor>
      <arglist>(ebisu_server_clock_t *clock, int64_t floor)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_server_clock_set_exact_for</name>
      <anchorfile>ebisu__server__clock_8h.html</anchorfile>
      <anchor>a6f638b441f2807465f011d84903daa57</anchor>
      <arglist>(ebisu_server_clock_t *clock, uint32_t seconds)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_server_clock_set_time</name>
      <anchorfile>ebisu__server__clock_8h.html</anchorfile>
      <anchor>aababfc05d7f0de3e9e719912c855cd37</anchor>
      <arglist>(ebisu_server_clock_t *clock, int64_t now)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_server_clock_override_time</name>
      <anchorfile>ebisu__server__clock_8h.html</anchorfile>
      <anchor>a010a4e3ea096d23d06d20f88a50df172</anchor>
      <arglist>(ebisu_server_clock_t *clock, int64_t now)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_socket.h</name>
    <path>include/</path>
    <filename>ebisu__socket_8h.html</filename>
    <includes id="ebisu__object_8h" name="ebisu_object.h" local="yes" import="no" module="no" objc="no">ebisu_object.h</includes>
    <class kind="struct">ebisu_socket_ops_t</class>
    <class kind="struct">ebisu_socket_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_TLS_PIN_SIZE</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>aeb8fc168da9cf5ce97af52a63d5a5ec3</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_sock_code_t</type>
      <name>ebisu_sock_code_t</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a2845d194b5ba641d5321831147cef126</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_sock_error_t</type>
      <name>ebisu_sock_error_t</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>af8cc3d6d42f30eea15da340261f2d657</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_tls_verify_t</type>
      <name>ebisu_tls_verify_t</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a56f12c83051e14dedca8c647b3cf041b</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_socket_t</type>
      <name>ebisu_socket_t</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>af0e306cd72dfb837b228cdc12fae19a7</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_socket_ops_t</type>
      <name>ebisu_socket_ops_t</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>af6e42460441a6c5a4a33d9086aba41e0</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_sock_code_t</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a7b634b2cbb6bc4349dab223fbee058ba</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_OK</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a7b634b2cbb6bc4349dab223fbee058baaba8e4dfed7fc8240ee78425110020017</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_FAIL</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a7b634b2cbb6bc4349dab223fbee058baa914e89bcb40f7ddc05c46892a3150874</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_AGAIN</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a7b634b2cbb6bc4349dab223fbee058baa3d0e5d85e07a8c0918b3b24ceaa53a44</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_sock_error_t</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_NONE</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963ab1081167e61254a9e5c105643e1ea671</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_DNS</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963a9372c342614a90ecd5b2bc32d982c9c3</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_CONNECT</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963a060e8ad7b6b55ad00dc10b1309a205a2</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_TLS</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963a0317b7ceb445d76314d2f153ddd59765</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_VERIFY</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963a22c267c81816001b90572b3f08bc8278</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_TIMEOUT</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963a4b34064a92d2a7a69201e8805b547887</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_CLOSED</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963ab7a641310a57f3a2e49eb2bd85746963</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_OTHER</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963a25c85a793f6a5231da0c877f65699d19</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_TLS_MISMATCH</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963af8d1c506381cd08ed02d703e77ee9cdc</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCK_ERROR_SETUP</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a19f16391089f04ceb79936a6ecc26963a348b95601e9836e6132ef045034c4fba</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_tls_verify_t</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a87249a7f26fd09c560c84470dd9cf721</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_TLS_VERIFY_FULL</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a87249a7f26fd09c560c84470dd9cf721a19aad6ac7a16aeb9e84fdb127057b433</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_TLS_VERIFY_CHAIN</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a87249a7f26fd09c560c84470dd9cf721ac6aa358ecd8803b20f817bbadbfc321b</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_TLS_VERIFY_PIN</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a87249a7f26fd09c560c84470dd9cf721a6e78929ffbf156570275febb010a6775</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_TLS_VERIFY_NONE</name>
      <anchorfile>ebisu__socket_8h.html</anchorfile>
      <anchor>a87249a7f26fd09c560c84470dd9cf721af2a23dcd681ed4fe49914eec24a69d59</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_socket_options.h</name>
    <path>include/</path>
    <filename>ebisu__socket__options_8h.html</filename>
    <includes id="ebisu__clock_8h" name="ebisu_clock.h" local="yes" import="no" module="no" objc="no">ebisu_clock.h</includes>
    <includes id="ebisu__log_8h" name="ebisu_log.h" local="yes" import="no" module="no" objc="no">ebisu_log.h</includes>
    <includes id="ebisu__socket_8h" name="ebisu_socket.h" local="yes" import="no" module="no" objc="no">ebisu_socket.h</includes>
    <includes id="ebisu__system_8h" name="ebisu_system.h" local="yes" import="no" module="no" objc="no">ebisu_system.h</includes>
    <class kind="struct">ebisu_socket_setup_info_t</class>
    <class kind="struct">ebisu_socket_options_t</class>
    <class kind="struct">ebisu_tls_options_t</class>
    <member kind="typedef">
      <type>enum ebisu_socket_stage_t</type>
      <name>ebisu_socket_stage_t</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>ae8f3ad79d0ec9a8cd888f1e65273debd</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_socket_setup_info_t</type>
      <name>ebisu_socket_setup_info_t</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a1146cc5e3d5aba6e3a7b6c5deea60a49</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>bool(*</type>
      <name>ebisu_socket_setup_t</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>ae35f5af41ab31547486ee341eeb4c0ce</anchor>
      <arglist>)(const ebisu_socket_setup_info_t *info, void *userdata)</arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_socket_options_t</type>
      <name>ebisu_socket_options_t</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>ad8bdd8727149e43b1ba8b398cade7039</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_tls_resumption_t</type>
      <name>ebisu_tls_resumption_t</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a56437a0d557be096da6ae640426fb1ee</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_tls_options_t</type>
      <name>ebisu_tls_options_t</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a37838f486cb6188ba3f700accab98690</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_socket_stage_t</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a83f213a9a001b3b32d3879f0e00f6efc</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCKET_STAGE_TCP</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a83f213a9a001b3b32d3879f0e00f6efca12b0f4cc6e8b3475bc40c8749ca47d31</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_SOCKET_STAGE_TLS</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a83f213a9a001b3b32d3879f0e00f6efca415fdef7dac51e44ed8fad3098b4bd2e</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_tls_resumption_t</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a69ca9dd2d78b589f2b7e52758e703fff</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_TLS_RESUMPTION_DEFAULT</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a69ca9dd2d78b589f2b7e52758e703fffa63f2ddc15f5b00ff44b4bb61cad7975c</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_TLS_RESUMPTION_OFF</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a69ca9dd2d78b589f2b7e52758e703fffa85732d82b1c69ecdb995d28181a78e20</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_TLS_RESUMPTION_ON</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a69ca9dd2d78b589f2b7e52758e703fffa904ecb4abb2b780b39e4ce0cd603fdd8</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_socket_options_init</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a47861f738b35305579e9d1f89a42910e</anchor>
      <arglist>(ebisu_socket_options_t *options)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_tls_options_init</name>
      <anchorfile>ebisu__socket__options_8h.html</anchorfile>
      <anchor>a636d4f7d61b3e197d706064d99fa5747</anchor>
      <arglist>(ebisu_tls_options_t *options)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_str.h</name>
    <path>include/</path>
    <filename>ebisu__str_8h.html</filename>
    <class kind="struct">ebisu_strbuf_t</class>
    <class kind="struct">ebisu_span_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_FIXED_MAX_DECIMALS</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a3a0b826d8230581af18a0e245964c599</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_strbuf_t</type>
      <name>ebisu_strbuf_t</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>afb7637ea30bc00a2c41e9a39883a464b</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_escape_t</type>
      <name>ebisu_escape_t</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a1012726ba7ce4d6ec49f25059cffbee0</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>enum ebisu_parse_err_t</type>
      <name>ebisu_parse_err_t</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a0665b9597a1372d128d16e50a96d710a</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_span_t</type>
      <name>ebisu_span_t</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a9a7c15b507dc86c7401f566823b004b4</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_escape_t</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>ad4cc414033ef78d0089f81c6ca99d064</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_ESCAPE_HEX</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>ad4cc414033ef78d0089f81c6ca99d064a0d040bafe2209b6b2650c131e3e5ed80</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_ESCAPE_CONTROL_NAMES</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>ad4cc414033ef78d0089f81c6ca99d064ae90fd1cc336f1af3b9ed551ae676a872</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_parse_err_t</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a0f1cfa4702e7646801104b7c0668e41f</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_PARSE_OK</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a0f1cfa4702e7646801104b7c0668e41fac15c39f6f9582e6150a32eb123c1feeb</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_PARSE_EMPTY</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a0f1cfa4702e7646801104b7c0668e41fa7fe348d416449fc51634402b55032711</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_PARSE_INVALID</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a0f1cfa4702e7646801104b7c0668e41faab3de77ee928d12b864b955c56ed2fb8</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_PARSE_RANGE</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a0f1cfa4702e7646801104b7c0668e41fa25a04a6edc9ef3102c66698b778a9887</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>size_t</type>
      <name>ebisu_strlcpy</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a9745d04f60b5f273f02d225029c110df</anchor>
      <arglist>(char *dst, const char *src, size_t size)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_init</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a987edf454101a781081e9108d6b4fddc</anchor>
      <arglist>(ebisu_strbuf_t *sb, char *buff, size_t size)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_append</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a63a3e1fc0d9f3115f766bbdb0f2ac7ca</anchor>
      <arglist>(ebisu_strbuf_t *sb, const char *s)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_append_n</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>afc58c3dfca8065f169584c6602b42ffe</anchor>
      <arglist>(ebisu_strbuf_t *sb, const char *s, size_t n)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_append_char</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a0bedd1eefba40e41227bc9a82545fa55</anchor>
      <arglist>(ebisu_strbuf_t *sb, char c)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_append_int</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a13a7a04399b6871f1503d0bc3011ec28</anchor>
      <arglist>(ebisu_strbuf_t *sb, int64_t v)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_append_uint</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a8d70c5227e7f945ff82f85f030549958</anchor>
      <arglist>(ebisu_strbuf_t *sb, uint64_t v)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_append_hex</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>ad278936c67df60098937976f7128e035</anchor>
      <arglist>(ebisu_strbuf_t *sb, uint64_t v, unsigned int min_digits)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_append_hex_bytes</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a50eb363ffdf48b70bc9c10b28269496b</anchor>
      <arglist>(ebisu_strbuf_t *sb, const uint8_t *bytes, size_t n)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_append_escaped</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>afc9ec97924993c102c65477534e0fcec</anchor>
      <arglist>(ebisu_strbuf_t *sb, const void *data, size_t n, ebisu_escape_t style)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_append_fixed</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a2ea1b86908eeb1b2665b396219ddbbc1</anchor>
      <arglist>(ebisu_strbuf_t *sb, int64_t v, unsigned int decimals)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_appendf</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a1e2690d387c0c7b2bbc2d2fa2ea4f2e6</anchor>
      <arglist>(ebisu_strbuf_t *sb, const char *fmt,...)</arglist>
    </member>
    <member kind="function">
      <type>char *</type>
      <name>ebisu_strbuf_room</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>aa73134d9c0c4cf2386aad8fdd4211ef4</anchor>
      <arglist>(ebisu_strbuf_t *sb, size_t *out_size)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>ebisu_strbuf_commit</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>aa782a5b6f9dc243137899592ba3c7c80</anchor>
      <arglist>(ebisu_strbuf_t *sb, size_t n)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_strbuf_ok</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>accb5345552bbd23ed89c21bfe269aa8e</anchor>
      <arglist>(const ebisu_strbuf_t *sb)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_parse_err_t</type>
      <name>ebisu_parse_uint</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a286c615bd69d98934e6f6930d9594164</anchor>
      <arglist>(const char *s, size_t len, uint64_t max, uint64_t *out)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_parse_err_t</type>
      <name>ebisu_parse_int</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a2565a3df671c2f7970aeb78e0836b377</anchor>
      <arglist>(const char *s, size_t len, int64_t min, int64_t max, int64_t *out)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_parse_err_t</type>
      <name>ebisu_parse_hex</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>add4a3ea64bded35ea45ca7ed037b3061</anchor>
      <arglist>(const char *s, size_t len, uint64_t max, uint64_t *out)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_parse_err_t</type>
      <name>ebisu_parse_hex_bytes</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>ac190c169a26b65b96b7c161fb30554e7</anchor>
      <arglist>(const char *s, size_t len, uint8_t *out, size_t out_size, size_t *out_len)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_parse_err_t</type>
      <name>ebisu_parse_fixed</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a5b2fc52ed6578fd55c0b4c42577bddad</anchor>
      <arglist>(const char *s, size_t len, unsigned int decimals, int64_t min, int64_t max, int64_t *out)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_span_t</type>
      <name>ebisu_span_from_str</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a3a857b01de4d73a6981918e9b75d6672</anchor>
      <arglist>(const char *s)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_span_next</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a565d367f09afd12c8391ae9da153ded0</anchor>
      <arglist>(ebisu_span_t *rest, char delim, ebisu_span_t *field)</arglist>
    </member>
    <member kind="function">
      <type>ebisu_span_t</type>
      <name>ebisu_span_trim</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>af46bdb83050e80e21758cb6f09ada6d8</anchor>
      <arglist>(ebisu_span_t s)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_span_eq</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a2a681adf4710e6b1342c21a034f56965</anchor>
      <arglist>(ebisu_span_t s, const char *literal)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_span_eq_nocase</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>acd68676a04fcd77f13d9ba3ab598b719</anchor>
      <arglist>(ebisu_span_t s, const char *literal)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_span_find</name>
      <anchorfile>ebisu__str_8h.html</anchorfile>
      <anchor>a867bc65afd856f0e94e9c23331a1dc22</anchor>
      <arglist>(ebisu_span_t s, const char *needle, size_t *out_offset)</arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_system.h</name>
    <path>include/</path>
    <filename>ebisu__system_8h.html</filename>
    <includes id="ebisu__clock_8h" name="ebisu_clock.h" local="yes" import="no" module="no" objc="no">ebisu_clock.h</includes>
    <includes id="ebisu__object_8h" name="ebisu_object.h" local="yes" import="no" module="no" objc="no">ebisu_object.h</includes>
    <class kind="struct">ebisu_system_ops_t</class>
    <class kind="struct">ebisu_system_t</class>
    <class kind="struct">ebisu_lock_ops_t</class>
    <class kind="struct">ebisu_lock_t</class>
    <member kind="typedef">
      <type>enum ebisu_task_code_t</type>
      <name>ebisu_task_code_t</name>
      <anchorfile>ebisu__system_8h.html</anchorfile>
      <anchor>aaa3b1940a5a1fe2b64e28b21470d52ff</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>void *(*</type>
      <name>EBISU_TASK_ENTRY</name>
      <anchorfile>ebisu__system_8h.html</anchorfile>
      <anchor>aa88036fe3014d1b2c19cd4808b5424d7</anchor>
      <arglist>)(void *value)</arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_system_t</type>
      <name>ebisu_system_t</name>
      <anchorfile>ebisu__system_8h.html</anchorfile>
      <anchor>a46cc0d1b6d1d6eea76e3dad3ec8115a1</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_lock_t</type>
      <name>ebisu_lock_t</name>
      <anchorfile>ebisu__system_8h.html</anchorfile>
      <anchor>a9c40062bf30682a38e5e15c6a30853e2</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_system_ops_t</type>
      <name>ebisu_system_ops_t</name>
      <anchorfile>ebisu__system_8h.html</anchorfile>
      <anchor>af1cb97f5f05599dd432cd58a05b321c3</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_lock_ops_t</type>
      <name>ebisu_lock_ops_t</name>
      <anchorfile>ebisu__system_8h.html</anchorfile>
      <anchor>abfd4a8c349bec0a5c1b5a97e25da50af</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumeration">
      <type></type>
      <name>ebisu_task_code_t</name>
      <anchorfile>ebisu__system_8h.html</anchorfile>
      <anchor>a90188fadee3bc027156aa75ab532454a</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_TASK_OK</name>
      <anchorfile>ebisu__system_8h.html</anchorfile>
      <anchor>a90188fadee3bc027156aa75ab532454aaf863eac8e63cbd311309257be98e8e4e</anchor>
      <arglist></arglist>
    </member>
    <member kind="enumvalue">
      <name>EBISU_TASK_FAIL</name>
      <anchorfile>ebisu__system_8h.html</anchorfile>
      <anchor>a90188fadee3bc027156aa75ab532454aa1d6a0d6fc52460c0722a3fb108fe3957</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="file">
    <name>ebisu_time.h</name>
    <path>include/</path>
    <filename>ebisu__time_8h.html</filename>
    <class kind="struct">ebisu_civil_time_t</class>
    <member kind="define">
      <type>#define</type>
      <name>EBISU_TIME_ISO8601_SIZE</name>
      <anchorfile>ebisu__time_8h.html</anchorfile>
      <anchor>aa6e5da2f2b7e54d7887d30dfd9ae61e8</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct ebisu_civil_time_t</type>
      <name>ebisu_civil_time_t</name>
      <anchorfile>ebisu__time_8h.html</anchorfile>
      <anchor>ad327c82321f65eb00b002979c91e19ea</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_time_from_civil</name>
      <anchorfile>ebisu__time_8h.html</anchorfile>
      <anchor>a5a0f3e53e949f6cad1134f58d1df632c</anchor>
      <arglist>(int year, int month, int day, int hour, int minute, int second, int64_t *out_seconds)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_time_to_civil</name>
      <anchorfile>ebisu__time_8h.html</anchorfile>
      <anchor>ac5e28e8f61669eb81df1ed85703267a6</anchor>
      <arglist>(int64_t seconds, ebisu_civil_time_t *out)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_time_is_leap_year</name>
      <anchorfile>ebisu__time_8h.html</anchorfile>
      <anchor>abaf4136e38720ea0c42f823ad8a00dbb</anchor>
      <arglist>(int year)</arglist>
    </member>
    <member kind="function">
      <type>int</type>
      <name>ebisu_time_days_in_month</name>
      <anchorfile>ebisu__time_8h.html</anchorfile>
      <anchor>a26d55f1eaaabab327ea726b7d305ae00</anchor>
      <arglist>(int year, int month)</arglist>
    </member>
    <member kind="function">
      <type>bool</type>
      <name>ebisu_time_format_iso8601</name>
      <anchorfile>ebisu__time_8h.html</anchorfile>
      <anchor>a8d1d9b65692d8ca2d529be2c16f3de7e</anchor>
      <arglist>(int64_t seconds, char sep, char *buff, size_t size)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_civil_time_t</name>
    <filename>structebisu__civil__time__t.html</filename>
    <member kind="variable">
      <type>int</type>
      <name>year</name>
      <anchorfile>structebisu__civil__time__t.html</anchorfile>
      <anchor>abb4eca81fdae088b09e6ca3cdd2bef5e</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>int</type>
      <name>month</name>
      <anchorfile>structebisu__civil__time__t.html</anchorfile>
      <anchor>a776a99e99d9af8e39db4c460dc7ac78d</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>int</type>
      <name>day</name>
      <anchorfile>structebisu__civil__time__t.html</anchorfile>
      <anchor>aeadd124b187fff8daa2c04b0831af49f</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>int</type>
      <name>hour</name>
      <anchorfile>structebisu__civil__time__t.html</anchorfile>
      <anchor>acc1eb569fcb52c1d6b94d882db794383</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>int</type>
      <name>minute</name>
      <anchorfile>structebisu__civil__time__t.html</anchorfile>
      <anchor>a5d122f787fdebe2bf6d6735d3c21530a</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>int</type>
      <name>second</name>
      <anchorfile>structebisu__civil__time__t.html</anchorfile>
      <anchor>a93d3b2af6194e4a47b6ff8800d0e1f89</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>int</type>
      <name>weekday</name>
      <anchorfile>structebisu__civil__time__t.html</anchorfile>
      <anchor>af9b043a87c344be4a1cb12aabb3a8f79</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_clock_ops_t</name>
    <filename>structebisu__clock__ops__t.html</filename>
    <member kind="variable">
      <type>bool(*</type>
      <name>now</name>
      <anchorfile>structebisu__clock__ops__t.html</anchorfile>
      <anchor>ad78d3b9f6b3e9d1df58c9f1d21d969f1</anchor>
      <arglist>)(ebisu_clock_t *self, int64_t *out_now)</arglist>
    </member>
    <member kind="variable">
      <type>void(*</type>
      <name>stated</name>
      <anchorfile>structebisu__clock__ops__t.html</anchorfile>
      <anchor>a7289e21f23a698efc050eedccc0d107c</anchor>
      <arglist>)(ebisu_clock_t *self, int64_t seconds)</arglist>
    </member>
    <member kind="variable">
      <type>void(*</type>
      <name>doubt</name>
      <anchorfile>structebisu__clock__ops__t.html</anchorfile>
      <anchor>a9a72cfea02e2a7a5a2753c902fedfd35</anchor>
      <arglist>)(ebisu_clock_t *self)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_clock_t</name>
    <filename>structebisu__clock__t.html</filename>
    <member kind="variable">
      <type>const ebisu_clock_ops_t *</type>
      <name>ops</name>
      <anchorfile>structebisu__clock__t.html</anchorfile>
      <anchor>a4090303610a4ca5836da3b0538f85e02</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_dns_addr_t</name>
    <filename>structebisu__dns__addr__t.html</filename>
    <member kind="variable">
      <type>int</type>
      <name>family</name>
      <anchorfile>structebisu__dns__addr__t.html</anchorfile>
      <anchor>a5d154cc2308828638a47a43b503e1b69</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>unsigned char</type>
      <name>bytes</name>
      <anchorfile>structebisu__dns__addr__t.html</anchorfile>
      <anchor>a263bdc2a0684b5208499fe9cdc47f803</anchor>
      <arglist>[16]</arglist>
    </member>
    <member kind="variable">
      <type>uint16_t</type>
      <name>port</name>
      <anchorfile>structebisu__dns__addr__t.html</anchorfile>
      <anchor>af9654eee7d078510bf8a7dfb5dc3cd77</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint32_t</type>
      <name>scope_id</name>
      <anchorfile>structebisu__dns__addr__t.html</anchorfile>
      <anchor>af7ea51fd4b560dd2bb8b1434b4264f37</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_dns_ops_t</name>
    <filename>structebisu__dns__ops__t.html</filename>
    <member kind="variable">
      <type>size_t(*</type>
      <name>servers</name>
      <anchorfile>structebisu__dns__ops__t.html</anchorfile>
      <anchor>a434b4ee4ff7734efe57464b7dd42a6cc</anchor>
      <arglist>)(ebisu_dns_t *self, ebisu_dns_addr_t *out, size_t max)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_dns_asked_t(*</type>
      <name>ask</name>
      <anchorfile>structebisu__dns__ops__t.html</anchorfile>
      <anchor>aa1dea27021c1e7218f5dfa2af5b503ae</anchor>
      <arglist>)(ebisu_dns_t *self, const ebisu_dns_addr_t *server, const unsigned char *query, size_t length, uint32_t timeout_ms, ebisu_dns_is_answer_t is_answer, void *userdata, char *why, size_t why_size)</arglist>
    </member>
    <member kind="variable">
      <type>uint32_t(*</type>
      <name>scope_of</name>
      <anchorfile>structebisu__dns__ops__t.html</anchorfile>
      <anchor>a40764e90b6b7813939cc6a8c076ead11</anchor>
      <arglist>)(ebisu_dns_t *self, const char *name)</arglist>
    </member>
    <member kind="variable">
      <type>bool(*</type>
      <name>scope_name</name>
      <anchorfile>structebisu__dns__ops__t.html</anchorfile>
      <anchor>ab79a096b4d87ef71e886a186835ead45</anchor>
      <arglist>)(ebisu_dns_t *self, uint32_t scope_id, char *out, size_t size)</arglist>
    </member>
    <member kind="variable">
      <type>long(*</type>
      <name>no_answer_error</name>
      <anchorfile>structebisu__dns__ops__t.html</anchorfile>
      <anchor>a54238f535bbec00b4f6a3aff028dcc43</anchor>
      <arglist>)(ebisu_dns_t *self)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_dns_t</name>
    <filename>structebisu__dns__t.html</filename>
    <member kind="variable">
      <type>const ebisu_dns_ops_t *</type>
      <name>ops</name>
      <anchorfile>structebisu__dns__t.html</anchorfile>
      <anchor>a32d67866df906e80d765f117dd1fde58</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_http_date_t</name>
    <filename>structebisu__http__date__t.html</filename>
  </compound>
  <compound kind="struct">
    <name>ebisu_http_handler_t</name>
    <filename>structebisu__http__handler__t.html</filename>
    <member kind="variable">
      <type>bool(*</type>
      <name>read_body</name>
      <anchorfile>structebisu__http__handler__t.html</anchorfile>
      <anchor>ade8447711b2d70e49285798a93788340</anchor>
      <arglist>)(char *buffer, size_t size, size_t *out_length, void *userdata)</arglist>
    </member>
    <member kind="variable">
      <type>bool(*</type>
      <name>on_response</name>
      <anchorfile>structebisu__http__handler__t.html</anchorfile>
      <anchor>a5daceeae048f88fb2d82615fb69b5c48</anchor>
      <arglist>)(uint16_t status, void *userdata)</arglist>
    </member>
    <member kind="variable">
      <type>bool(*</type>
      <name>on_header</name>
      <anchorfile>structebisu__http__handler__t.html</anchorfile>
      <anchor>a5ccb7c7a89b91d638b30eb4fab78dd59</anchor>
      <arglist>)(const char *field, size_t length, void *userdata)</arglist>
    </member>
    <member kind="variable">
      <type>bool(*</type>
      <name>on_body</name>
      <anchorfile>structebisu__http__handler__t.html</anchorfile>
      <anchor>a2ec16923e775cb384cf356d3be25a71d</anchor>
      <arglist>)(const char *data, size_t length, void *userdata)</arglist>
    </member>
    <member kind="variable">
      <type>void *</type>
      <name>userdata</name>
      <anchorfile>structebisu__http__handler__t.html</anchorfile>
      <anchor>ab676b70d12e1aeffde9b08d0d54855aa</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_http_ops_t</name>
    <filename>structebisu__http__ops__t.html</filename>
    <member kind="variable">
      <type>ebisu_http_code_t(*</type>
      <name>perform</name>
      <anchorfile>structebisu__http__ops__t.html</anchorfile>
      <anchor>a6c1003f8b9fa04a8faecfab8809494f7</anchor>
      <arglist>)(ebisu_http_t *self, const ebisu_http_request_t *request, const ebisu_http_handler_t *handler, ebisu_http_response_t *out_response)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_http_request_t</name>
    <filename>structebisu__http__request__t.html</filename>
    <member kind="variable">
      <type>const char *</type>
      <name>method</name>
      <anchorfile>structebisu__http__request__t.html</anchorfile>
      <anchor>a825c18c9c33b134f286faf2f9482a134</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const char *</type>
      <name>host</name>
      <anchorfile>structebisu__http__request__t.html</anchorfile>
      <anchor>a2d3e912027af13b9aaa74a8c6b47ebe8</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const char *</type>
      <name>path</name>
      <anchorfile>structebisu__http__request__t.html</anchorfile>
      <anchor>a7613945cbed703813d60aa527e3e2975</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>bool</type>
      <name>tls</name>
      <anchorfile>structebisu__http__request__t.html</anchorfile>
      <anchor>ab040c6d2e516a5bdfbcab3e974ce307b</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint16_t</type>
      <name>port</name>
      <anchorfile>structebisu__http__request__t.html</anchorfile>
      <anchor>a779e24b79640a8b43d54526b478b9592</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const char *</type>
      <name>headers</name>
      <anchorfile>structebisu__http__request__t.html</anchorfile>
      <anchor>aa8e0769cfd48d07d522ff196ccde9dfc</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>size_t</type>
      <name>headers_length</name>
      <anchorfile>structebisu__http__request__t.html</anchorfile>
      <anchor>a0973b40ddf903243513e5a3df2933a2d</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>size_t</type>
      <name>body_length</name>
      <anchorfile>structebisu__http__request__t.html</anchorfile>
      <anchor>a3bbd8d97e5c021d90360f75b964c20fd</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint32_t</type>
      <name>timeout_ms</name>
      <anchorfile>structebisu__http__request__t.html</anchorfile>
      <anchor>a8901c5cb0be960e6e5deaa9c7282ae0c</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_http_response_t</name>
    <filename>structebisu__http__response__t.html</filename>
    <member kind="variable">
      <type>uint16_t</type>
      <name>status</name>
      <anchorfile>structebisu__http__response__t.html</anchorfile>
      <anchor>a91a0de3c198cd66891556270c370cf32</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>bool</type>
      <name>header_skipped</name>
      <anchorfile>structebisu__http__response__t.html</anchorfile>
      <anchor>a37e795119916cbff899bac676e08a3c7</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>ebisu_sock_error_t</type>
      <name>sock_error</name>
      <anchorfile>structebisu__http__response__t.html</anchorfile>
      <anchor>a8aa87c2f11cd8d1e00e66383fb38b095</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>long</type>
      <name>sock_error_detail</name>
      <anchorfile>structebisu__http__response__t.html</anchorfile>
      <anchor>a592fe46dcb8df8c65cad2476c4cbf7a3</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_http_t</name>
    <filename>structebisu__http__t.html</filename>
    <member kind="variable">
      <type>const ebisu_http_ops_t *</type>
      <name>ops</name>
      <anchorfile>structebisu__http__t.html</anchorfile>
      <anchor>a84b65ef3d5f9feba0698049f697e2094</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_lock_ops_t</name>
    <filename>structebisu__lock__ops__t.html</filename>
    <member kind="variable">
      <type>void(*</type>
      <name>lock</name>
      <anchorfile>structebisu__lock__ops__t.html</anchorfile>
      <anchor>a745899b14950b7ba82f33d2cc6a85174</anchor>
      <arglist>)(ebisu_lock_t *self)</arglist>
    </member>
    <member kind="variable">
      <type>void(*</type>
      <name>unlock</name>
      <anchorfile>structebisu__lock__ops__t.html</anchorfile>
      <anchor>a25112960416a6dabd5b93862db66528a</anchor>
      <arglist>)(ebisu_lock_t *self)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_lock_t</name>
    <filename>structebisu__lock__t.html</filename>
    <member kind="variable">
      <type>const ebisu_lock_ops_t *</type>
      <name>ops</name>
      <anchorfile>structebisu__lock__t.html</anchorfile>
      <anchor>a71d30ddec61e4e6d4790bab56b4c0fa5</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_log_fanout_t</name>
    <filename>structebisu__log__fanout__t.html</filename>
    <member kind="variable">
      <type>ebisu_logger_t</type>
      <name>base</name>
      <anchorfile>structebisu__log__fanout__t.html</anchorfile>
      <anchor>ac8ac9936c9fe790257ec129b4cb5d635</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_log_level_filter_t</name>
    <filename>structebisu__log__level__filter__t.html</filename>
    <member kind="variable">
      <type>ebisu_logger_t</type>
      <name>base</name>
      <anchorfile>structebisu__log__level__filter__t.html</anchorfile>
      <anchor>a310479de70149a5fdd142958b3cc31bd</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_log_slot_t</name>
    <filename>structebisu__log__slot__t.html</filename>
    <member kind="variable">
      <type>ebisu_logger_t</type>
      <name>base</name>
      <anchorfile>structebisu__log__slot__t.html</anchorfile>
      <anchor>ae8aeae760e5f6a9d987c5fadae59a295</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_logger_ops_t</name>
    <filename>structebisu__logger__ops__t.html</filename>
    <member kind="variable">
      <type>void(*</type>
      <name>log</name>
      <anchorfile>structebisu__logger__ops__t.html</anchorfile>
      <anchor>af27fdf43827399fa9407f8cb6000b0e8</anchor>
      <arglist>)(ebisu_logger_t *self, ebisu_log_level_t level, const char *fmt, va_list args)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_logger_t</name>
    <filename>structebisu__logger__t.html</filename>
    <member kind="variable">
      <type>const ebisu_logger_ops_t *</type>
      <name>ops</name>
      <anchorfile>structebisu__logger__t.html</anchorfile>
      <anchor>a664af796bdac52391732995055c0d340</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_mqtt_connect_t</name>
    <filename>structebisu__mqtt__connect__t.html</filename>
    <member kind="variable">
      <type>const char *</type>
      <name>host</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>adbcf00e9cd68f374eddaad01ae76cbe9</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint16_t</type>
      <name>port</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>a9e043bac0c0d75e67f8b638d693c834c</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>bool</type>
      <name>tls</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>aa18c91b0b7904844f3f5764443cc9987</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>ebisu_mqtt_version_t</type>
      <name>version</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>ac8ca3937f291d12a17462a5b92f3e3ea</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const char *</type>
      <name>client_id</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>a797af2597a051cb2ea75436f6ad0fe70</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const char *</type>
      <name>username</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>a23938d7f62b5f9abaa83c1b4d61eb579</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const char *</type>
      <name>password</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>a29921a932ecadeea961b94e1c8b3bb16</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint16_t</type>
      <name>keep_alive_sec</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>a10685aa0785aaf8d15fc930666353124</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>bool</type>
      <name>clean_session</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>a69f30f9b1c1caa5bec1bffedd63424b6</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const ebisu_mqtt_message_t *</type>
      <name>will</name>
      <anchorfile>structebisu__mqtt__connect__t.html</anchorfile>
      <anchor>a229274d0426b183b035d94d5d9536d3e</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_mqtt_handler_t</name>
    <filename>structebisu__mqtt__handler__t.html</filename>
    <member kind="variable">
      <type>void(*</type>
      <name>on_message</name>
      <anchorfile>structebisu__mqtt__handler__t.html</anchorfile>
      <anchor>a593ee757c36c2bcafa14bba962387eea</anchor>
      <arglist>)(const ebisu_mqtt_message_t *message, void *userdata)</arglist>
    </member>
    <member kind="variable">
      <type>void(*</type>
      <name>on_puback</name>
      <anchorfile>structebisu__mqtt__handler__t.html</anchorfile>
      <anchor>af06a2e0b16340b0f559006f6ec949a02</anchor>
      <arglist>)(uint16_t packet_id, void *userdata)</arglist>
    </member>
    <member kind="variable">
      <type>void(*</type>
      <name>on_dropped</name>
      <anchorfile>structebisu__mqtt__handler__t.html</anchorfile>
      <anchor>a5db0817554c22559daf419edbd515f61</anchor>
      <arglist>)(size_t length, void *userdata)</arglist>
    </member>
    <member kind="variable">
      <type>void *</type>
      <name>userdata</name>
      <anchorfile>structebisu__mqtt__handler__t.html</anchorfile>
      <anchor>af7755c45cfcb6edf96381d29a9eaad9e</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_mqtt_message_t</name>
    <filename>structebisu__mqtt__message__t.html</filename>
    <member kind="variable">
      <type>const char *</type>
      <name>topic</name>
      <anchorfile>structebisu__mqtt__message__t.html</anchorfile>
      <anchor>a4248f00bd4afd48376b25549321ca830</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>size_t</type>
      <name>topic_length</name>
      <anchorfile>structebisu__mqtt__message__t.html</anchorfile>
      <anchor>a038d353d37f086b90b910a74a31191bc</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const char *</type>
      <name>payload</name>
      <anchorfile>structebisu__mqtt__message__t.html</anchorfile>
      <anchor>aed455c53e37c2d0b69c03a723ee0d3f9</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>size_t</type>
      <name>payload_length</name>
      <anchorfile>structebisu__mqtt__message__t.html</anchorfile>
      <anchor>a0f99f7fde3d29c50cfdaa1a1bc6bf1a1</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint8_t</type>
      <name>qos</name>
      <anchorfile>structebisu__mqtt__message__t.html</anchorfile>
      <anchor>a1f8fb4c2b24839972d0756ba88518cef</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>bool</type>
      <name>retain</name>
      <anchorfile>structebisu__mqtt__message__t.html</anchorfile>
      <anchor>aa2e61e010ea5f1f669ec8c87a3d36fc0</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>bool</type>
      <name>dup</name>
      <anchorfile>structebisu__mqtt__message__t.html</anchorfile>
      <anchor>a188be50fb55adf67279f5f17a1115ff5</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint16_t</type>
      <name>packet_id</name>
      <anchorfile>structebisu__mqtt__message__t.html</anchorfile>
      <anchor>aac86c4557814b4fe09e3264b745f8563</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_mqtt_ops_t</name>
    <filename>structebisu__mqtt__ops__t.html</filename>
    <member kind="variable">
      <type>ebisu_mqtt_code_t(*</type>
      <name>connect</name>
      <anchorfile>structebisu__mqtt__ops__t.html</anchorfile>
      <anchor>aad6e82e2fa3e19fc9a20a41a22db1793</anchor>
      <arglist>)(ebisu_mqtt_t *self, const ebisu_mqtt_connect_t *connect, ebisu_mqtt_status_t *out_status)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_mqtt_code_t(*</type>
      <name>subscribe</name>
      <anchorfile>structebisu__mqtt__ops__t.html</anchorfile>
      <anchor>a968dc7614999bf8ccc5b9a4927c22108</anchor>
      <arglist>)(ebisu_mqtt_t *self, const ebisu_mqtt_subscription_t *subscriptions, size_t count, const ebisu_mqtt_handler_t *handler, uint8_t *out_granted, ebisu_mqtt_status_t *out_status)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_mqtt_code_t(*</type>
      <name>publish</name>
      <anchorfile>structebisu__mqtt__ops__t.html</anchorfile>
      <anchor>a1c0e3cfb58c6de3eacf237b7876488b3</anchor>
      <arglist>)(ebisu_mqtt_t *self, const ebisu_mqtt_message_t *message, uint16_t *out_packet_id, ebisu_mqtt_status_t *out_status)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_mqtt_code_t(*</type>
      <name>wait</name>
      <anchorfile>structebisu__mqtt__ops__t.html</anchorfile>
      <anchor>ab43caf74f270c431733e1d09bfff2fe4</anchor>
      <arglist>)(ebisu_mqtt_t *self, uint32_t timeout_ms, const ebisu_mqtt_handler_t *handler, ebisu_mqtt_status_t *out_status)</arglist>
    </member>
    <member kind="variable">
      <type>void(*</type>
      <name>disconnect</name>
      <anchorfile>structebisu__mqtt__ops__t.html</anchorfile>
      <anchor>adff2df6735ef9b41f51f5b40268654d5</anchor>
      <arglist>)(ebisu_mqtt_t *self)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_mqtt_status_t</name>
    <filename>structebisu__mqtt__status__t.html</filename>
    <member kind="variable">
      <type>int</type>
      <name>connack</name>
      <anchorfile>structebisu__mqtt__status__t.html</anchorfile>
      <anchor>a80dea8601f3a038cc19615daf9b093ff</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>bool</type>
      <name>session_present</name>
      <anchorfile>structebisu__mqtt__status__t.html</anchorfile>
      <anchor>a24226eb3e8c3fe4b1fd6328c0132c9af</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint32_t</type>
      <name>detail</name>
      <anchorfile>structebisu__mqtt__status__t.html</anchorfile>
      <anchor>af75cc87bd97787602b5861e9bd3755fc</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>ebisu_sock_error_t</type>
      <name>sock_error</name>
      <anchorfile>structebisu__mqtt__status__t.html</anchorfile>
      <anchor>a55988677dd17b4e8d9a0406ec9620219</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>long</type>
      <name>sock_error_detail</name>
      <anchorfile>structebisu__mqtt__status__t.html</anchorfile>
      <anchor>a9f58d0f8c8263b60186796e84acdff7a</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint32_t</type>
      <name>waited_ms</name>
      <anchorfile>structebisu__mqtt__status__t.html</anchorfile>
      <anchor>ab4d86737ac2b85f056c606e836169927</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_mqtt_subscription_t</name>
    <filename>structebisu__mqtt__subscription__t.html</filename>
    <member kind="variable">
      <type>const char *</type>
      <name>topic</name>
      <anchorfile>structebisu__mqtt__subscription__t.html</anchorfile>
      <anchor>a0e2abbb05be46a0f11b555b7070e9a0a</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint8_t</type>
      <name>qos</name>
      <anchorfile>structebisu__mqtt__subscription__t.html</anchorfile>
      <anchor>adf54a1f72b4e1005cfe8eef6ee17176c</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_mqtt_t</name>
    <filename>structebisu__mqtt__t.html</filename>
    <member kind="variable">
      <type>const ebisu_mqtt_ops_t *</type>
      <name>ops</name>
      <anchorfile>structebisu__mqtt__t.html</anchorfile>
      <anchor>a90266c3f226fead41eb123d318506da0</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_server_clock_t</name>
    <filename>structebisu__server__clock__t.html</filename>
    <member kind="variable">
      <type>ebisu_clock_t</type>
      <name>base</name>
      <anchorfile>structebisu__server__clock__t.html</anchorfile>
      <anchor>a12a3e719ad2b71eea0934f1d309304f4</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_socket_ops_t</name>
    <filename>structebisu__socket__ops__t.html</filename>
    <member kind="variable">
      <type>ebisu_sock_code_t(*</type>
      <name>connect</name>
      <anchorfile>structebisu__socket__ops__t.html</anchorfile>
      <anchor>ad7c954a124d7f7029c24052e1fbdc2c2</anchor>
      <arglist>)(ebisu_socket_t *self, const char *host, uint16_t port)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_sock_code_t(*</type>
      <name>send</name>
      <anchorfile>structebisu__socket__ops__t.html</anchorfile>
      <anchor>adb543d912cc7f9758ed4713cfeed4666</anchor>
      <arglist>)(ebisu_socket_t *self, const char *buffer, size_t length, size_t *out_sent_length)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_sock_code_t(*</type>
      <name>recv</name>
      <anchorfile>structebisu__socket__ops__t.html</anchorfile>
      <anchor>a28417969117e077e747944faac38efa8</anchor>
      <arglist>)(ebisu_socket_t *self, char *buffer, size_t length_to_read, size_t *out_actual_length)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_sock_code_t(*</type>
      <name>close</name>
      <anchorfile>structebisu__socket__ops__t.html</anchorfile>
      <anchor>afab911ce1025829b38f7df1096e67e7b</anchor>
      <arglist>)(ebisu_socket_t *self)</arglist>
    </member>
    <member kind="variable">
      <type>bool(*</type>
      <name>recv_timed_out</name>
      <anchorfile>structebisu__socket__ops__t.html</anchorfile>
      <anchor>af8c5f0ab8132bb300aa61db25a4a8073</anchor>
      <arglist>)(ebisu_socket_t *self)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_sock_error_t(*</type>
      <name>last_error</name>
      <anchorfile>structebisu__socket__ops__t.html</anchorfile>
      <anchor>a7d723df34a7a3ec7b0813d4949375fda</anchor>
      <arglist>)(ebisu_socket_t *self, long *out_detail)</arglist>
    </member>
    <member kind="variable">
      <type>bool(*</type>
      <name>recv_wait</name>
      <anchorfile>structebisu__socket__ops__t.html</anchorfile>
      <anchor>a4b245d596fc7e2c6937a70794b6cd031</anchor>
      <arglist>)(ebisu_socket_t *self, uint32_t timeout_ms)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_socket_options_t</name>
    <filename>structebisu__socket__options__t.html</filename>
    <member kind="variable">
      <type>unsigned int</type>
      <name>to_recv</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>a187d8f77b5246fb8d5f16630c64345d9</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>unsigned int</type>
      <name>to_send</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>af0afd679f949ffee56ea3087b4c2d1ff</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>unsigned int</type>
      <name>to_connect</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>adbba72e1239fc3916fb87c92fe903d86</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>unsigned int</type>
      <name>keepalive_idle</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>a03e6ee0ac53fe1812d1e8cbd8962e664</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>unsigned int</type>
      <name>keepalive_interval</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>aaa5d89b4edd4e170980017af798ef6b5</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>unsigned int</type>
      <name>keepalive_count</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>a449769af1e514297b2ec412914a42c41</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>bool</type>
      <name>nodelay</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>aba6be52cb9ff74ed400df183e30894d7</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>ebisu_logger_t *</type>
      <name>logger</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>a224f3cf2c0ae568140ef2cf94215cee5</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>ebisu_socket_setup_t</type>
      <name>setup</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>a5ce2e24740f778d4d64e0205bf0b7d4d</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>void *</type>
      <name>setup_userdata</name>
      <anchorfile>structebisu__socket__options__t.html</anchorfile>
      <anchor>a99384ee35e3bb5afcb92493de0be798e</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_socket_setup_info_t</name>
    <filename>structebisu__socket__setup__info__t.html</filename>
    <member kind="variable">
      <type>ebisu_socket_stage_t</type>
      <name>stage</name>
      <anchorfile>structebisu__socket__setup__info__t.html</anchorfile>
      <anchor>a6d5a4ab038781c99f2426d07be293da5</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const char *</type>
      <name>host</name>
      <anchorfile>structebisu__socket__setup__info__t.html</anchorfile>
      <anchor>a8b8d2da029ba756f3bceff4c33c2d472</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>uint16_t</type>
      <name>port</name>
      <anchorfile>structebisu__socket__setup__info__t.html</anchorfile>
      <anchor>aae4322ae4613f6987897b96b23eda4fa</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>void *</type>
      <name>native</name>
      <anchorfile>structebisu__socket__setup__info__t.html</anchorfile>
      <anchor>a4e9b2f903fc1e28c5a309113fcbee18f</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const void *</type>
      <name>address</name>
      <anchorfile>structebisu__socket__setup__info__t.html</anchorfile>
      <anchor>a4f8e3ade044929964ebb42a12979126f</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>size_t</type>
      <name>address_size</name>
      <anchorfile>structebisu__socket__setup__info__t.html</anchorfile>
      <anchor>a365ca227d66c616c579f6dadab6bdf8d</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_socket_t</name>
    <filename>structebisu__socket__t.html</filename>
    <member kind="variable">
      <type>const ebisu_socket_ops_t *</type>
      <name>ops</name>
      <anchorfile>structebisu__socket__t.html</anchorfile>
      <anchor>aff2c41c492bffd29686c2970f4a4a375</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_span_t</name>
    <filename>structebisu__span__t.html</filename>
    <member kind="variable">
      <type>const char *</type>
      <name>ptr</name>
      <anchorfile>structebisu__span__t.html</anchorfile>
      <anchor>a6207e249a9dd0f045c9e77fd06a3876f</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>size_t</type>
      <name>len</name>
      <anchorfile>structebisu__span__t.html</anchorfile>
      <anchor>aa597a17c8246dc8eede20ae9ecbbc0e7</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_strbuf_t</name>
    <filename>structebisu__strbuf__t.html</filename>
    <member kind="variable">
      <type>char *</type>
      <name>buff</name>
      <anchorfile>structebisu__strbuf__t.html</anchorfile>
      <anchor>a0387a9ac7fc90b16ebd2ce20af50eccd</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>size_t</type>
      <name>size</name>
      <anchorfile>structebisu__strbuf__t.html</anchorfile>
      <anchor>a0f33a1d98be1357c1aa03020b0d2fdad</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>size_t</type>
      <name>len</name>
      <anchorfile>structebisu__strbuf__t.html</anchorfile>
      <anchor>af8dac0456b018f8ca649265733b8bcdd</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>bool</type>
      <name>overflow</name>
      <anchorfile>structebisu__strbuf__t.html</anchorfile>
      <anchor>a47b6dc470f254a39b91a70175c9b3c91</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_system_ops_t</name>
    <filename>structebisu__system__ops__t.html</filename>
    <member kind="variable">
      <type>ebisu_task_code_t(*</type>
      <name>task_create</name>
      <anchorfile>structebisu__system__ops__t.html</anchorfile>
      <anchor>acb93b9e260c324f9f727d1eacefc5c94</anchor>
      <arglist>)(ebisu_system_t *self, const char *name, EBISU_TASK_ENTRY entry, void *entry_param)</arglist>
    </member>
    <member kind="variable">
      <type>void(*</type>
      <name>delay_ms</name>
      <anchorfile>structebisu__system__ops__t.html</anchorfile>
      <anchor>a28038f19ac8ae6170f028a366571e505</anchor>
      <arglist>)(ebisu_system_t *self, uint32_t msec)</arglist>
    </member>
    <member kind="variable">
      <type>uint64_t(*</type>
      <name>monotonic_ms</name>
      <anchorfile>structebisu__system__ops__t.html</anchorfile>
      <anchor>a2a245518f6edc8e03312e7458e4fd730</anchor>
      <arglist>)(ebisu_system_t *self)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_lock_t *(*</type>
      <name>lock_create</name>
      <anchorfile>structebisu__system__ops__t.html</anchorfile>
      <anchor>a3cf0f64ecc56d7494a3d33aaf8c37e6e</anchor>
      <arglist>)(ebisu_system_t *self)</arglist>
    </member>
    <member kind="variable">
      <type>void(*</type>
      <name>lock_destroy</name>
      <anchorfile>structebisu__system__ops__t.html</anchorfile>
      <anchor>a1e28958beee31fa3491dd625d3a2f3cc</anchor>
      <arglist>)(ebisu_system_t *self, ebisu_lock_t *lock)</arglist>
    </member>
    <member kind="variable">
      <type>ebisu_clock_t *(*</type>
      <name>clock</name>
      <anchorfile>structebisu__system__ops__t.html</anchorfile>
      <anchor>ad813b06ac9cd4cb07ea051160cd83ae6</anchor>
      <arglist>)(ebisu_system_t *self)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_system_t</name>
    <filename>structebisu__system__t.html</filename>
    <member kind="variable">
      <type>const ebisu_system_ops_t *</type>
      <name>ops</name>
      <anchorfile>structebisu__system__t.html</anchorfile>
      <anchor>a9710fe0c41ebd32f126d0d00b73fbb81</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>ebisu_tls_options_t</name>
    <filename>structebisu__tls__options__t.html</filename>
    <member kind="variable">
      <type>ebisu_tls_verify_t</type>
      <name>verify</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>a74d40de14f6dd038064417fe0fb3efff</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const unsigned char *</type>
      <name>pin</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>afd1b79a64d31992b8cf3856bfc5430fb</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const unsigned char *</type>
      <name>ca</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>a94ea728afb700764ce07568bb2b08a01</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>size_t</type>
      <name>ca_size</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>a1fa6beca503740c57fd21f5e1fb7ba18</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>const char *</type>
      <name>ca_file</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>aec89aa0f1c08da21c12dd90dc7949fdc</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>ebisu_tls_resumption_t</type>
      <name>resumption</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>a52e1c5d6afc666869a047aa63efb43d5</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>unsigned int</type>
      <name>session_lifetime</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>a95e9cf1616d56e7b3779f28bd097d46a</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>ebisu_clock_t *</type>
      <name>clock</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>a1933a00b703bc6d9cc1d3167c9e3248f</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>unsigned int</type>
      <name>to_handshake</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>abe158bda6242eac9d23dab0fc612b647</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>ebisu_system_t *</type>
      <name>system</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>a10aea4bcfe0facd16cc2ddca3ccf9fe4</anchor>
      <arglist></arglist>
    </member>
    <member kind="variable">
      <type>ebisu_logger_t *</type>
      <name>logger</name>
      <anchorfile>structebisu__tls__options__t.html</anchorfile>
      <anchor>a64041df0cb5493d13dd71a7aee1f3ee7</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="page">
    <name>index</name>
    <title>core</title>
    <filename>index.html</filename>
    <docanchor file="index.html" title="core">core_readme</docanchor>
  </compound>
</tagfile>
