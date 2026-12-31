/*
ShaderGlass: shader effect overlay
Copyright (C) 2021-2025 mausimus (mausimus.net)
https://github.com/mausimus/ShaderGlass
GNU General Public License v3.0

Modified for this project, 2026-12-31: only draws a captured window with one preset, into a texture
that the caller gives. The window, the swap chain, the timing and the other modes were removed.
*/

#pragma once

#include "pch.h"

#include "Preset.h"
#include "ShaderPass.h"
#include "Shaders/PreprocessShaderDef.h"

// What to read and where to draw it, in pixels.
struct Geometry
{
    SIZE  input {};        // size of the captured texture
    RECT  crop {};         // emulated image, in this texture
    float pixelSize {1.0f}; // pixels of this texture per emulated pixel
    SIZE  output {};       // size of the output texture
    RECT  dest {};         // where to draw the image, in the output texture

    bool operator==(const Geometry& other) const
    {
        return input.cx == other.input.cx && input.cy == other.input.cy && EqualRect(&crop, &other.crop) && pixelSize == other.pixelSize && output.cx == other.output.cx &&
               output.cy == other.output.cy && EqualRect(&dest, &other.dest);
    }
};

// One preset, ready to draw. Every function throws on failure, and must be called on the thread
// that owns the device context.
class ShaderGlass
{
public:
    ShaderGlass(winrt::com_ptr<ID3D11Device> device, winrt::com_ptr<ID3D11DeviceContext> context, std::unique_ptr<PresetDef> presetDef);
    ~ShaderGlass();

    ShaderGlass(const ShaderGlass&)            = delete;
    ShaderGlass& operator=(const ShaderGlass&) = delete;

    void Render(ID3D11Texture2D* input, const Geometry& geometry, ID3D11Texture2D* output, ID3D11RenderTargetView* outputTarget, int frameNo);

private:
    void                            ResetParams();
    void                            Resize(const Geometry& geometry);
    void                            CreatePasses();
    void                            CopyFeedback(ID3D11Texture2D* output);
    void                            CopyHistory();
    winrt::com_ptr<ID3D11Texture2D> CreateTexture(UINT width, UINT height, DXGI_FORMAT format, bool target);
    winrt::com_ptr<ID3D11ShaderResourceView> CreateView(ID3D11Texture2D* texture);

    winrt::com_ptr<ID3D11Device>             m_device;
    winrt::com_ptr<ID3D11DeviceContext>      m_context;
    winrt::com_ptr<ID3D11RasterizerState>    m_rasterizerState;
    winrt::com_ptr<ID3D11Texture2D>          m_preprocessedTexture;
    winrt::com_ptr<ID3D11RenderTargetView>   m_preprocessedRenderTarget;
    winrt::com_ptr<ID3D11ShaderResourceView> m_originalView;

    // The order matters: a pass refers to its preset, and a preset to its definition.
    std::unique_ptr<PresetDef> m_presetDef;
    Preset                     m_preset;
    PreprocessShaderDef        m_preprocessShaderDef;
    PresetDef                  m_preprocessPresetDef;
    Preset                     m_preprocessPreset;
    Shader                     m_preprocessShader;
    ShaderPass                 m_preprocessPass;
    std::vector<ShaderPass>    m_shaderPasses;

    std::vector<winrt::com_ptr<ID3D11Texture2D>>                    m_passTextures;
    std::vector<winrt::com_ptr<ID3D11RenderTargetView>>             m_passTargets;
    std::map<std::string, winrt::com_ptr<ID3D11ShaderResourceView>> m_passResources;

    Geometry m_geometry;
    bool     m_ready {false};
    bool     m_requiresFeedback {false};
    int      m_requiresHistory {0};
};
