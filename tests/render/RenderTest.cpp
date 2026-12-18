#include "RenderTest.h"

#include <mge/procgen/Image.h>
#include <mge/procgen/ImageDiff.h>

#include <cstdlib>
#include <filesystem>
#include <optional>

namespace mge_test {

    namespace {
        bool updateGoldens() {
            const char* env = std::getenv("MGE_UPDATE_GOLDEN");
            return env && std::string(env) == "1";
        }

        mge::Image toImage(const Image& image) {
            return mge::Image::fromPixels(image.width, image.height, image.rgba);
        }

        bool writePng(const std::filesystem::path& path, const mge::Image& image) {
            std::filesystem::create_directories(path.parent_path());
            return mge::writePng(image, path, mge::PngCompression::Deflate);
        }
    }

    Image renderOffscreen(mge::GpuDevice& device, std::uint32_t width, std::uint32_t height,
                          const glm::vec4& clearColor, bool withDepth, const DrawFunction& draw) {
        mge::GpuTexture color = device.createRenderTarget(width, height);
        mge::GpuTexture depth;
        if (withDepth) depth = device.createDepthTarget(width, height);
        mge::CommandBuffer cmd = device.acquireCommandBuffer();
        {
            mge::ColorTarget target;
            target.texture = color.get();
            target.clearColor = clearColor;
            mge::DepthTarget depthTarget;
            depthTarget.texture = depth.get();
            mge::RenderPass pass = cmd.beginRenderPass(target, withDepth ? &depthTarget : nullptr);
            if (draw) draw(cmd, pass);
        }
        cmd.submitAndWait();
        return {width, height, device.downloadTexture(color, width, height)};
    }

    GoldenResult compareWithGolden(const std::string& name, const Image& image,
                                   const GoldenOptions& options) {
        GoldenResult result;
        const std::filesystem::path golden = std::filesystem::path(MGE_GOLDEN_DIR) / (name + ".png");
        const std::filesystem::path outDir = std::filesystem::path(MGE_RENDER_OUTPUT_DIR);

        const mge::Image rendered = toImage(image);
        if (updateGoldens()) {
            result.passed = writePng(golden, rendered);
            result.message = "MGE_UPDATE_GOLDEN=1: golden reference overwritten at " + golden.string();
            return result;
        }

        std::string error;
        const std::optional<mge::Image> reference = mge::readPng(golden, &error);
        if (!reference) {
            writePng(outDir / (name + ".png"), rendered);
            result.message = "Golden reference " + golden.string() + " cannot be read (" + error +
                             "; generate it with MGE_UPDATE_GOLDEN=1; rendered output saved to " +
                             outDir.string() + ")";
            return result;
        }
        mge::ImageDiffOptions diffOptions;
        diffOptions.channelTolerance = options.channelTolerance;
        diffOptions.maxDifferentFraction = float(options.maxDifferentPixels);
        const mge::ImageDiffResult diff = mge::diffImages(*reference, rendered, diffOptions);
        if (!diff.sameSize) {
            result.message = "Image size differs from golden reference " + golden.string();
            return result;
        }
        result.differentFraction = double(diff.differentFraction);
        result.passed = diff.passed;
        if (!result.passed) {
            writePng(outDir / (name + ".png"), rendered);
            writePng(outDir / (name + "_diff.png"), diff.diff);
            result.message = name + ": " + std::to_string(diff.differentPixels) + " different pixels (" +
                             std::to_string(result.differentFraction * 100.0) + " %, max channel delta " +
                             std::to_string(diff.maxChannelDelta) + "); see " + outDir.string();
        }
        return result;
    }
}
