#include "View.hpp"

auto makeView(
    Camera const&         camera,
    RigidTransform const& transform,
    float                 aspect) -> View
{
    return View{
        .viewProjectionMatrix =
            camera.getProjectionMatrix(aspect)
            * camera.getViewMatrix(transform.translation, transform.rotation),
    };
}
