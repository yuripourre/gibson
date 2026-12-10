# The OpenAI-compatible endpoint on 127.0.0.1 that sends each request to a paired
# computer serving the model. Knows nothing of ShareService: it is handed two functions.
gibson_package(llm
    SOURCES
        LlmApiServer.cpp
        LlmEndpoint.cpp
        LlmModels.cpp
        LlmRequest.cpp
        LlmRouter.cpp
    DEPENDS
        gibson_share
        gibson_util
        PkgConfig::GLIB)
