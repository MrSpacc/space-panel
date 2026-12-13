find_package(Qt6 REQUIRED COMPONENTS Concurrent)

add_library(qbt_webui STATIC
    # headers
    api/apicontroller.h
    api/apierror.h
    api/apistatus.h
    api/appcontroller.h
    api/authcontroller.h
    api/clientdatacontroller.h
    api/isessionmanager.h
    api/logcontroller.h
    api/monitoringcontroller.h
    api/panelcontroller.h
    api/rsscontroller.h
    api/searchcontroller.h
    api/securitycontroller.h
    api/synccontroller.h
    api/torrentcreatorcontroller.h
    api/torrentscontroller.h
    api/transfercontroller.h
    api/serialize/serialize_torrent.h
    clientdatastorage.h
    monitoring.h
    panelsettings.h
    requestorigin.h
    scriptpolicy.h
    searchjobmanager.h
    securityguard.h
    securitylog.h
    siteconfig.h
    sitemanager.h
    systemsites.h
    translationutils.h
    webapplication.h
    websession.h
    webui.h

    # sources
    api/apicontroller.cpp
    api/apierror.cpp
    api/appcontroller.cpp
    api/authcontroller.cpp
    api/clientdatacontroller.cpp
    api/logcontroller.cpp
    api/monitoringcontroller.cpp
    api/panelcontroller.cpp
    api/rsscontroller.cpp
    api/searchcontroller.cpp
    api/securitycontroller.cpp
    api/synccontroller.cpp
    api/torrentcreatorcontroller.cpp
    api/torrentscontroller.cpp
    api/transfercontroller.cpp
    api/serialize/serialize_torrent.cpp
    clientdatastorage.cpp
    monitoring.cpp
    panelsettings.cpp
    requestorigin.cpp
    scriptpolicy.cpp
    searchjobmanager.cpp
    securityguard.cpp
    securitylog.cpp
    siteconfig.cpp
    sitemanager.cpp
    systemsites.cpp
    translationutils.cpp
    webapplication.cpp
    websession.cpp
    webui.cpp
)

target_sources(qbt_webui INTERFACE www/webui.qrc)

target_link_libraries(qbt_webui PRIVATE qbt_base Qt::Concurrent)

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(qbt-guard-nft EXCLUDE_FROM_ALL guardnft.cpp)
    target_compile_features(qbt-guard-nft PRIVATE cxx_std_20)
endif()
