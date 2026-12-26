#include <mge/graphics/RigDraw.h>

#include <mge/core/ScratchVector.h>
#include <mge/graphics/Batch2D.h>

namespace mge {

    void drawRig2D(Batch2D& batch, const Texture2D* texture, const RigPlayer2D& player, const RigDraw& draw) {
        if (player.valid()) drawRig2D(batch, texture, player.rig(), player.pose(), player.joints(), draw);
    }

    void drawRig2D(Batch2D& batch, const Texture2D* texture, const Rig2D& rig, const RigPose2D& pose,
                   const std::vector<glm::mat3x2>& joints, const RigDraw& draw) {
        ScratchVector<glm::vec2> points;
        TrianglesDraw mesh;
        mesh.nearest = draw.nearest;
        mesh.normalMap = draw.normalMap;
        const glm::mat3x2 place = draw.place();
        for (const std::uint16_t slot : pose.order) {
            mesh.tint = draw.tint * pose.colors[slot];
            const int index = pose.pieces[slot];
            if (index < 0 || mesh.tint.a <= 0.0f) continue;
            rigSlotVertices(rig, pose, joints, slot, place, *points);
            const RigPiece2D& piece = rig.pieces[static_cast<std::size_t>(index)];
            mesh.points = points->data();
            mesh.uvs = piece.uvs.data();
            mesh.indices = piece.indices.data();
            mesh.indexCount = piece.indices.size();
            batch.triangles(texture, mesh);
        }
    }

} // namespace mge
