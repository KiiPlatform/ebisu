<?xml version='1.0' encoding='UTF-8' standalone='yes' ?>
<tagfile doxygen_version="1.15.0">
  <compound kind="file">
    <name>kmqtt.h</name>
    <path>include/</path>
    <filename>kmqtt_8h.html</filename>
    <class kind="struct">kmqtt_t</class>
    <member kind="define">
      <type>#define</type>
      <name>KMQTT_RECV_AGAIN_WAIT_MS</name>
      <anchorfile>kmqtt_8h.html</anchorfile>
      <anchor>a2f4d9ecb28e000ac930bda29e21d868e</anchor>
      <arglist></arglist>
    </member>
    <member kind="typedef">
      <type>struct kmqtt_t</type>
      <name>kmqtt_t</name>
      <anchorfile>kmqtt_8h.html</anchorfile>
      <anchor>abf6d7ecce823fe54d057853a9e59461e</anchor>
      <arglist></arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>kmqtt_init</name>
      <anchorfile>kmqtt_8h.html</anchorfile>
      <anchor>accda7906a0e320c7f8065b6ae6e590d8</anchor>
      <arglist>(kmqtt_t *mqtt)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>kmqtt_set_socket</name>
      <anchorfile>kmqtt_8h.html</anchorfile>
      <anchor>a4cb834d14a382e3217073569248a2c7f</anchor>
      <arglist>(kmqtt_t *mqtt, ebisu_socket_t *socket, uint32_t to_recv_sec)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>kmqtt_set_buff</name>
      <anchorfile>kmqtt_8h.html</anchorfile>
      <anchor>a4ab551ff80068abc5ee98788b5e2d844</anchor>
      <arglist>(kmqtt_t *mqtt, char *buff, size_t buff_size)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>kmqtt_set_system</name>
      <anchorfile>kmqtt_8h.html</anchorfile>
      <anchor>a06d44690496784c328e3d6724ed9e99f</anchor>
      <arglist>(kmqtt_t *mqtt, ebisu_system_t *system)</arglist>
    </member>
    <member kind="function">
      <type>void</type>
      <name>kmqtt_set_logger</name>
      <anchorfile>kmqtt_8h.html</anchorfile>
      <anchor>a28e4470dae6cdb233418024353fe12f5</anchor>
      <arglist>(kmqtt_t *mqtt, ebisu_logger_t *logger)</arglist>
    </member>
  </compound>
  <compound kind="struct">
    <name>kmqtt_t</name>
    <filename>structkmqtt__t.html</filename>
    <member kind="variable">
      <type>ebisu_mqtt_t</type>
      <name>base</name>
      <anchorfile>structkmqtt__t.html</anchorfile>
      <anchor>a06b8be61fc3f616ba34b1066c7027712</anchor>
      <arglist></arglist>
    </member>
  </compound>
  <compound kind="page">
    <name>index</name>
    <title>kmqtt</title>
    <filename>index.html</filename>
    <docanchor file="index.html" title="kmqtt">kmqtt_readme</docanchor>
  </compound>
</tagfile>
