#include "RenderCore.hpp"

RenderCore::RenderCore(
    std::vector<char const*> const& instanceExtensions,
    std::vector<char const*> const& deviceExtensions,
    bool                            enableValidationLayer)
    : instance{
          instanceExtensions,
          enableValidationLayer},
      physicalDevice{
          instance,
          deviceExtensions},
      device{
          physicalDevice,
          deviceExtensions},
      allocator{
          instance,
          physicalDevice,
          device},
      descriptorHeap{
          device,
          physicalDevice,
          allocator}
{
}
