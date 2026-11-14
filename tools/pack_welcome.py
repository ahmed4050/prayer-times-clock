"""Pack the Arabic masks rendered by generate_welcome.ps1 for LVGL 8."""
from pathlib import Path
from PIL import Image

root = Path(__file__).resolve().parents[1]
lines = ['#pragma once', '#include <lvgl.h>']
for name in ('name', 'welcome'):
    mask = Image.open(root / 'welcome-assets' / f'{name}.png').getchannel('A')
    width, height = mask.size
    pixels = ','.join(str(v) for v in mask.tobytes())
    lines.append(f'static const uint8_t {name}_pixels[] = {{{pixels}}};')
    lines.append(
        f'static const lv_img_dsc_t {name}_image = '
        f'{{{{LV_IMG_CF_ALPHA_8BIT,0,0,{width},{height}}},'
        f'{width * height},{name}_pixels}};'
    )
(root / 'src' / 'welcome_images.h').write_text('\n'.join(lines), encoding='utf-8')
