/*
 * Build-configuration overlay for the whole-file DMA port.
 *
 * The generic x86 autoconf enables SWIOTLB and IOMMU_DMA.  This machine has
 * neither: DMA is direct, identity-mapped and cache-coherent.  Upstream
 * supports CONFIG_SWIOTLB=n / CONFIG_IOMMU_DMA=n, so select exactly that for
 * kernel/dma/{mapping,direct}.c instead of stubbing the disabled paths.
 */
#include <generated/autoconf.h>

/*
 * Upstream treats "not set" as undefined, not as 0: several dma headers use
 * #ifdef CONFIG_SWIOTLB.  Undefine only, so IS_ENABLED() is false and the
 * #ifdef paths disappear exactly as in a .config with these options off.
 */
#undef CONFIG_SWIOTLB
#undef CONFIG_IOMMU_DMA
