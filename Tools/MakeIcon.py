from PIL import Image, ImageDraw

SIZE = 256
img = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
draw = ImageDraw.Draw(img)

# Rounded dark tile
draw.rounded_rectangle([6, 6, SIZE - 7, SIZE - 7], radius=52, fill=(27, 30, 37, 255))

# Isometric cube
top = [(128, 46), (212, 94), (128, 142), (44, 94)]
left = [(44, 94), (128, 142), (128, 230), (44, 182)]
right = [(212, 94), (128, 142), (128, 230), (212, 182)]
draw.polygon(top, fill=(248, 168, 66, 255))
draw.polygon(left, fill=(196, 111, 30, 255))
draw.polygon(right, fill=(226, 137, 42, 255))
draw.line(top + [top[0]], fill=(255, 219, 170, 160), width=3)
draw.line(left + [left[0]], fill=(255, 219, 170, 90), width=2)
draw.line(right + [right[0]], fill=(255, 219, 170, 90), width=2)

# Save a preview and the multi-resolution icon used by WiX/Explorer.
img.save("Installer/Assets/HXEngine.png")
img.save(
    "Installer/Assets/HXEngine.ico",
    sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)],
)
print("icon written")
