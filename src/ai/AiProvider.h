#pragma once
#include <QString>
#include <QVector>

namespace cad::ai {
// OpenAI-compatible provider preset. Any service exposing /chat/completions can be
// added here or configured manually (base URL + model + key), so the integration is
// not tied to a single vendor.
struct Provider {
    QString id,name,baseUrl,model,key;
    bool local=false;
};
inline QVector<Provider> defaultProviders(){
    return {
        {"deepseek","Deepseek","https://api.deepseek.com/v1","deepseek-chat",{},false},
        {"openai","OpenAI","https://api.openai.com/v1","gpt-4o-mini",{},false},
        {"moonshot","Moonshot / Kimi","https://api.moonshot.cn/v1","moonshot-v1-8k",{},false},
        {"qwen","Qwen / 通义","https://dashscope.aliyuncs.com/compatible-mode/v1","qwen-plus",{},false},
        {"zhipu","智谱 GLM","https://open.bigmodel.cn/api/paas/v4","glm-4-flash",{},false},
        {"ollama","Ollama（本地）","http://localhost:11434/v1","llama3",{},true},
    };
}
}