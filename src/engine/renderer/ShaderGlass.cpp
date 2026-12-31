/*
ShaderGlass: shader effect overlay
Copyright (C) 2021-2025 mausimus (mausimus.net)
https://github.com/mausimus/ShaderGlass
GNU General Public License v3.0

Modified for this project, 2026-12-31: see ShaderGlass.h.
*/

#include "pch.h"

#include "ShaderGlass.h"
#include "Errors.h"

namespace
{
// The swap chain and the captured frames have the same format.
constexpr DXGI_FORMAT InputFormat = DXGI_FORMAT_B8G8R8A8_UNORM;

const float Black[4] = {0, 0, 0, 1.0f};

UINT ScaledSize(UINT source, UINT viewport, float scale, bool toViewport, bool absolute)
{
    const float size = absolute ? scale : (toViewport ? viewport : source) * scale;
    return static_cast<UINT>(std::clamp(size, 1.0f, static_cast<float>(D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)));
}

float4 SizeParam(UINT width, UINT height)
{
    return {static_cast<float>(width), static_cast<float>(height), 1.0f / width, 1.0f / height};
}
} // namespace

ShaderGlass::ShaderGlass(winrt::com_ptr<ID3D11Device> device, winrt::com_ptr<ID3D11DeviceContext> context, std::unique_ptr<PresetDef> presetDef) :
    m_device(device), m_context(context), m_presetDef(std::move(presetDef)), m_preset(*m_presetDef), m_preprocessPreset(m_preprocessPresetDef),
    m_preprocessShader(m_preprocessShaderDef), m_preprocessPass(m_preprocessShader, m_preprocessPreset, true)
{
    if(m_presetDef->ShaderDefs.empty())
        throw std::runtime_error("The preset has no shader.");

    D3D11_RASTERIZER_DESC desc = {};
    desc.CullMode              = D3D11_CULL_NONE;
    desc.FillMode              = D3D11_FILL_SOLID;
    CheckGraphics(m_device->CreateRasterizerState(&desc, m_rasterizerState.put()));

    m_preprocessShader.Create(m_device);
    m_preprocessPass.Initialize(m_device, m_context);
    float vertical = 0.0f;
    m_preprocessShader.SetParam("SGVertical", &vertical);

    m_preset.Create(m_device);
    m_shaderPasses.reserve(m_preset.m_shaders.size());
    for(auto& shader : m_preset.m_shaders)
        m_shaderPasses.emplace_back(shader, m_preset, m_device, m_context);

    for(const auto& pass : m_shaderPasses)
    {
        m_requiresFeedback |= pass.RequiresFeedback();
        m_requiresHistory = std::max(m_requiresHistory, pass.RequiresHistory());
    }

    ResetParams();
}

ShaderGlass::~ShaderGlass() = default;

void ShaderGlass::ResetParams()
{
    for(auto& shader : m_preset.m_shaders)
    {
        for(auto& param : shader.Params())
        {
            if(param->size != 4 || param->name == "FrameCount")
                continue;

            float value = param->defaultValue;
            for(const auto& override : m_presetDef->Overrides)
            {
                if(override.name == param->name)
                {
                    value = override.value;
                    break;
                }
            }
            shader.SetParam(param, &value);
        }
    }
}

winrt::com_ptr<ID3D11Texture2D> ShaderGlass::CreateTexture(UINT width, UINT height, DXGI_FORMAT format, bool target)
{
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width                = width;
    desc.Height               = height;
    desc.MipLevels            = 1;
    desc.ArraySize            = 1;
    desc.Format               = format;
    desc.SampleDesc.Count     = 1;
    desc.Usage                = D3D11_USAGE_DEFAULT;
    desc.BindFlags            = D3D11_BIND_SHADER_RESOURCE | (target ? D3D11_BIND_RENDER_TARGET : 0);

    winrt::com_ptr<ID3D11Texture2D> texture;
    CheckGraphics(m_device->CreateTexture2D(&desc, nullptr, texture.put()));
    return texture;
}

winrt::com_ptr<ID3D11ShaderResourceView> ShaderGlass::CreateView(ID3D11Texture2D* texture)
{
    winrt::com_ptr<ID3D11ShaderResourceView> view;
    CheckGraphics(m_device->CreateShaderResourceView(texture, nullptr, view.put()));
    return view;
}

void ShaderGlass::Resize(const Geometry& geometry)
{
    const LONG cropWidth  = geometry.crop.right - geometry.crop.left;
    const LONG cropHeight = geometry.crop.bottom - geometry.crop.top;

    // Size of the preprocessed input, which is 'Original' for the shader chain
    const UINT originalWidth  = std::max(1u, static_cast<UINT>(cropWidth / geometry.pixelSize));
    const UINT originalHeight = std::max(1u, static_cast<UINT>(cropHeight / geometry.pixelSize));
    const UINT viewportWidth  = static_cast<UINT>(geometry.dest.right - geometry.dest.left);
    const UINT viewportHeight = static_cast<UINT>(geometry.dest.bottom - geometry.dest.top);

    m_originalView             = nullptr;
    m_preprocessedRenderTarget = nullptr;
    m_preprocessedTexture      = CreateTexture(originalWidth, originalHeight, InputFormat, true);
    m_originalView             = CreateView(m_preprocessedTexture.get());
    CheckGraphics(m_device->CreateRenderTargetView(m_preprocessedTexture.get(), nullptr, m_preprocessedRenderTarget.put()));

    std::map<std::string, float4>    textureSizes;
    std::vector<std::array<UINT, 4>> passSizes;
    textureSizes.insert(std::make_pair("Original", SizeParam(originalWidth, originalHeight)));
    textureSizes.insert(std::make_pair("FinalViewport", SizeParam(viewportWidth, viewportHeight)));

    // preprocess takes original texture full size
    m_preprocessPass.Resize(geometry.input.cx, geometry.input.cy, originalWidth, originalHeight, textureSizes, passSizes);

    UINT sourceWidth  = originalWidth;
    UINT sourceHeight = originalHeight;
    for(size_t p = 0; p < m_shaderPasses.size(); p++)
    {
        if(p == m_shaderPasses.size() - 1) // last shader scales source to viewport
        {
            passSizes.push_back({sourceWidth, sourceHeight, viewportWidth, viewportHeight});
            break;
        }

        const auto& shader       = m_shaderPasses[p].m_shader;
        const UINT  outputWidth  = ScaledSize(sourceWidth, viewportWidth, shader.m_scaleX, shader.m_scaleViewportX, shader.m_scaleAbsoluteX);
        const UINT  outputHeight = ScaledSize(sourceHeight, viewportHeight, shader.m_scaleY, shader.m_scaleViewportY, shader.m_scaleAbsoluteY);
        passSizes.push_back({sourceWidth, sourceHeight, outputWidth, outputHeight});
        if(!shader.m_alias.empty())
        {
            textureSizes.insert(std::make_pair(shader.m_alias, SizeParam(outputWidth, outputHeight)));
            textureSizes.insert(std::make_pair(shader.m_alias + "Feedback", SizeParam(outputWidth, outputHeight)));
        }
        sourceWidth  = outputWidth;
        sourceHeight = outputHeight;
    }

    // call resize once all textureSizes are determined
    for(size_t p = 0; p < m_shaderPasses.size(); p++)
        m_shaderPasses[p].Resize(passSizes[p][0], passSizes[p][1], passSizes[p][2], passSizes[p][3], textureSizes, passSizes);

    // crop via scale & translation
    const float scaleX = static_cast<float>(geometry.input.cx) / cropWidth;
    const float scaleY = static_cast<float>(geometry.input.cy) / cropHeight;
    const float moveX  = -(2.0f * geometry.crop.left - geometry.input.cx) / cropWidth - 1.0f;
    const float moveY  = (2.0f * geometry.crop.top - geometry.input.cy) / cropHeight + 1.0f;

    // offset to move away from edges; needed to consistently pick up n-th input pixel if asked to
    m_preprocessPass.UpdateMVP(scaleX, scaleY, moveX + 0.0001f, moveY + 0.0001f);
}

void ShaderGlass::CreatePasses()
{
    m_passTargets.clear();
    m_passTextures.clear();
    m_passResources.clear();

    for(auto& texture : m_preset.m_textures)
        m_passResources.insert(std::make_pair(texture.second.m_name, texture.second.m_textureView));
    m_passResources.insert(std::make_pair("Original", m_originalView));

    m_preprocessPass.m_targetView = m_preprocessedRenderTarget.get();

    for(size_t p = 0; p < m_shaderPasses.size(); p++)
    {
        const auto& pass   = m_shaderPasses[p];
        const auto& shader = pass.m_shader;
        const auto  number = std::to_string(p);
        const bool  last   = p == m_shaderPasses.size() - 1;

        if(!last)
        {
            const auto passTexture = CreateTexture(pass.m_destWidth, pass.m_destHeight, shader.m_format, true);
            m_passTextures.push_back(passTexture);

            winrt::com_ptr<ID3D11RenderTargetView> passTarget;
            CheckGraphics(m_device->CreateRenderTargetView(passTexture.get(), nullptr, passTarget.put()));
            m_passTargets.push_back(passTarget);

            const auto passResource = CreateView(passTexture.get());
            m_passResources.insert(std::make_pair("PassOutput" + number, passResource));
            if(!shader.m_alias.empty())
                m_passResources.insert(std::make_pair(shader.m_alias, passResource));

            m_shaderPasses[p].m_targetView     = passTarget.get();
            m_shaderPasses[p + 1].m_sourceView = passResource.get();
        }

        if(m_requiresFeedback)
        {
            // the last pass is copied from the output
            const auto feedbackTexture = CreateTexture(pass.m_destWidth, pass.m_destHeight, last ? InputFormat : shader.m_format, false);
            m_passTextures.push_back(feedbackTexture);
            const auto feedbackResource = CreateView(feedbackTexture.get());
            m_passResources.insert(std::make_pair("PassFeedback" + number, feedbackResource));
            if(!shader.m_alias.empty())
                m_passResources.insert(std::make_pair(shader.m_alias + "Feedback", feedbackResource));
        }
    }

    for(int h = 1; h <= m_requiresHistory; h++)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        m_preprocessedTexture->GetDesc(&desc);
        const auto historyTexture = CreateTexture(desc.Width, desc.Height, InputFormat, false);
        m_passTextures.push_back(historyTexture);
        m_passResources.insert(std::make_pair("OriginalHistory" + std::to_string(h), CreateView(historyTexture.get())));
    }
}

void ShaderGlass::Render(ID3D11Texture2D* input, const Geometry& geometry, ID3D11Texture2D* output, ID3D11RenderTargetView* outputTarget, int frameNo)
{
    if(!m_ready || !(geometry == m_geometry))
    {
        m_ready = false;
        Resize(geometry);
        CreatePasses();
        m_geometry = geometry;
        m_ready    = true;
    }

    m_context->RSSetState(m_rasterizerState.get());
    m_context->ClearRenderTargetView(outputTarget, Black);

    // The captured texture can be larger than the window, or smaller while it changes size
    m_context->ClearRenderTargetView(m_preprocessedRenderTarget.get(), Black);
    m_preprocessPass.Render(CreateView(input).get(), m_passResources, frameNo, 0, 0);

    m_shaderPasses.front().m_sourceView = m_originalView.get();
    m_shaderPasses.back().m_targetView  = outputTarget;
    for(size_t p = 0; p < m_shaderPasses.size(); p++)
    {
        const bool last = p == m_shaderPasses.size() - 1;
        m_shaderPasses[p].Render(m_passResources, frameNo, last ? geometry.dest.left : 0, last ? geometry.dest.top : 0);
    }

    if(m_requiresFeedback)
        CopyFeedback(output);
    if(m_requiresHistory)
        CopyHistory();
}

void ShaderGlass::CopyFeedback(ID3D11Texture2D* output)
{
    const size_t last = m_shaderPasses.size() - 1;
    for(size_t p = 0; p <= last; p++)
    {
        winrt::com_ptr<ID3D11Resource> feedbackResource;
        m_passResources.at("PassFeedback" + std::to_string(p))->GetResource(feedbackResource.put());

        if(p < last)
        {
            winrt::com_ptr<ID3D11Resource> outputResource;
            m_passResources.at("PassOutput" + std::to_string(p))->GetResource(outputResource.put());
            m_context->CopyResource(feedbackResource.get(), outputResource.get());
            continue;
        }

        // copy the visible part of the output as last pass feedback
        const RECT& dest = m_geometry.dest;
        const RECT  all {0, 0, m_geometry.output.cx, m_geometry.output.cy};
        RECT        visible;
        if(IntersectRect(&visible, &dest, &all))
        {
            const D3D11_BOX box {static_cast<UINT>(visible.left), static_cast<UINT>(visible.top), 0, static_cast<UINT>(visible.right), static_cast<UINT>(visible.bottom), 1};
            m_context->CopySubresourceRegion(feedbackResource.get(), 0, visible.left - dest.left, visible.top - dest.top, 0, output, 0, &box);
        }
    }
}

void ShaderGlass::CopyHistory()
{
    // reuse the oldest texture for the current image, and move the others one frame back
    const auto oldest = m_passResources.at("OriginalHistory" + std::to_string(m_requiresHistory));
    for(int h = m_requiresHistory; h > 1; h--)
        m_passResources["OriginalHistory" + std::to_string(h)] = m_passResources["OriginalHistory" + std::to_string(h - 1)];
    m_passResources["OriginalHistory1"] = oldest;

    winrt::com_ptr<ID3D11Resource> resource;
    oldest->GetResource(resource.put());
    m_context->CopyResource(resource.get(), m_preprocessedTexture.get());
}
