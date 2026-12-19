"""Render the music-box ornament through Blender MCP, in an isolated .blend."""
import asyncio
import shutil
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client


async def render():
    root = Path(__file__).resolve().parents[2]
    target = root / "projects/christmas_ai/art/bauble.png"
    target.parent.mkdir(parents=True, exist_ok=True)
    blender, mcp = shutil.which("blender"), shutil.which("blender-mcp")
    if not blender or not mcp:
        raise SystemExit("Install Blender and blender-mcp on PATH.")
    with TemporaryDirectory(prefix="xmas-art-") as tmp:
        blank = Path(tmp) / "empty.blend"
        subprocess.run([blender, "--background", "--factory-startup", "--python-exit-code", "1",
                        "--python-expr", "import bpy; bpy.ops.wm.read_factory_settings(use_empty=True); "
                        f"bpy.ops.wm.save_as_mainfile(filepath={str(blank)!r})"], check=True)
        code = f"OUTPUT = {str(target)!r}\n" + Path(__file__).with_name("bauble.py").read_text()
        async with stdio_client(StdioServerParameters(command=mcp)) as pipes:
            async with ClientSession(*pipes) as session:
                await session.initialize()
                result = await session.call_tool("execute_blender_code_for_cli",
                                                {"blend_file": str(blank), "code": code})
                if result.isError:
                    raise RuntimeError(result.content[0].text)
                print(result.content[0].text)
                if not target.is_file():
                    raise RuntimeError("Missing rendered image")


if __name__ == "__main__":
    asyncio.run(render())
