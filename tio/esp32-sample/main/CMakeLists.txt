# ebisu is required as idf_component.yml has it: the component manager adds it
# to the requirements. The CA certificates are the FreeRTOS sample's, those Kii
# Cloud's certificates chain to: see ../../freertos-sample/ca.pem.
idf_component_register(
    SRCS app_main.c sample_log.c
    INCLUDE_DIRS .
    REQUIRES esp_event esp_netif nvs_flash protocol_examples_common
    EMBED_TXTFILES ${CMAKE_CURRENT_LIST_DIR}/../../freertos-sample/ca.pem)
