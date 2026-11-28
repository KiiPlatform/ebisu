#include "kii_object_impl.h"
#include "kii_impl.h"
#include "kii_req_impl.h"

kii_code_t _post_object(
        kii_t* kii,
        const kii_bucket_t* bucket,
        const char* object_data,
        const char* object_content_type)
{
    _kii_req_set_host(kii, kii->_app_host);
    _kii_req_set_method(kii, "POST");

    kii_code_t ret = _set_bucket_path(kii, bucket, "/objects", "", "");
    if (ret != KII_ERR_OK) {
        return ret;
    }

    // Request headers.
    ret = _set_app_id_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_app_key_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_auth_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_object_content_type(kii, object_content_type);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    // Request body
    ret = _set_req_body(kii, object_data);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    return _req_send(kii);
}

kii_code_t _put_object(
        kii_t* kii,
        const kii_bucket_t* bucket,
        const char* object_id,
        const char* object_data,
        const char* opt_object_content_type,
        const char* opt_etag
        )
{
    _kii_req_set_host(kii, kii->_app_host);
    _kii_req_set_method(kii, "PUT");

    kii_code_t ret = _set_bucket_path(kii,bucket, "/objects/", object_id, "");
    if (ret != KII_ERR_OK) {
        return ret;
    }

    // Request headers.
    ret = _set_app_id_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_app_key_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_auth_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_object_content_type(kii, opt_object_content_type);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_if_match(kii, opt_etag);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    ret = _set_req_body(kii, object_data);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    return _req_send(kii);
}

kii_code_t _patch_object(
        kii_t* kii,
        const kii_bucket_t* bucket,
        const char* object_id,
        const char* patch_data,
        const char* opt_etag)
{
    _kii_req_set_host(kii, kii->_app_host);
    _kii_req_set_method(kii, "PATCH");

    kii_code_t ret = _set_bucket_path(kii,bucket, "/objects/", object_id, "");
    if (ret != KII_ERR_OK) {
        return ret;
    }

    // Request headers.
    ret = _set_app_id_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_app_key_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_auth_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_if_match(kii, opt_etag);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    ret = _set_req_body(kii, patch_data);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    return _req_send(kii);
}

kii_code_t _delete_object(
        kii_t* kii,
        const kii_bucket_t* bucket,
        const char* object_id)
{
    _kii_req_set_host(kii, kii->_app_host);
    _kii_req_set_method(kii, "DELETE");

    kii_code_t ret = _set_bucket_path(kii,bucket, "/objects/", object_id, "");
    if (ret != KII_ERR_OK) {
        return ret;
    }

    // Request headers.
    ret = _set_app_id_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_app_key_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_auth_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_req_body(kii, "");
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    return _req_send(kii);
}

kii_code_t _get_object(
        kii_t *kii,
        const kii_bucket_t *bucket,
        const char *object_id)
{
    _kii_req_set_host(kii, kii->_app_host);
    _kii_req_set_method(kii, "GET");

    kii_code_t ret = _set_bucket_path(kii,bucket, "/objects/", object_id, "");
    if (ret != KII_ERR_OK) {
        return ret;
    }

    // Request headers.
    ret = _set_app_id_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_app_key_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_auth_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_req_body(kii, "");
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    return _req_send(kii);
}

kii_code_t _upload_body(
        kii_t* kii,
        const kii_bucket_t* bucket,
        const char* object_id,
        const char* body_content_type)
{
    _kii_req_set_host(kii, kii->_app_host);
    _kii_req_set_method(kii, "PUT");

    kii_code_t ret = _set_bucket_path(kii,bucket, "/objects/", object_id, "/body");
    if (ret != KII_ERR_OK) {
        return ret;
    }

    // Request headers.
    ret = _set_app_id_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_app_key_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_auth_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_object_body_content_type(kii, body_content_type);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    return _req_send(kii);
}

kii_code_t _download_body(
        kii_t* kii,
        const kii_bucket_t* bucket,
        const char* object_id)
{
    _kii_req_set_host(kii, kii->_app_host);
    _kii_req_set_method(kii, "GET");

    kii_code_t ret = _set_bucket_path(kii,bucket, "/objects/", object_id, "/body");
    if (ret != KII_ERR_OK) {
        return ret;
    }

    // Request headers.
    ret = _set_app_id_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_app_key_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_auth_header(kii);
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }
    ret = _set_req_body(kii, "");
    if (ret != KII_ERR_OK) {
        _req_headers_free_all(kii);
        return ret;
    }

    return _req_send(kii);
}
