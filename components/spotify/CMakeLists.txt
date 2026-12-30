idf_component_register(
    SRCS
        "HttpClient.cpp"
        "SpotifyClient.cpp"
        "SpotifyLinkServer.cpp"
        "Spotify.cpp"
        "SpotifyQueueItem.cpp"
        "SpotifyThumbnails.cpp"
        "JpegPsram.c"
    INCLUDE_DIRS
        "."
    REQUIRES
        mbedtls
        esp_http_client
        esp_http_server
        esp_netif
        nlohmann-json
        param
        wifi
        ui
        cast
        esp_new_jpeg
        libpng
)

# Route esp_new_jpeg's internal-RAM-first buffers through JpegPsram.c.
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=jpeg_calloc_inner" "-Wl,--wrap=jpeg_calloc_align_inner"
    "-Wl,-u,__wrap_jpeg_calloc_inner" "-Wl,-u,__wrap_jpeg_calloc_align_inner")
