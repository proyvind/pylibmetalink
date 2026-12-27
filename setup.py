# Copyright (c) 2008 Per Øyvind Karlsen <peroyvind@mandriva.org>
# All rights reserved.
from setuptools import Extension, setup

VERSION = "0.1"

setup(
    version=VERSION,
    ext_modules=[
        Extension(
            "cMetalink",
            sources=["libmetalink.c"],
            depends=["libmetalink.h"],
            libraries=["metalink"],
            extra_compile_args=["-Wall", "-Wextra"],
            define_macros=[("VERSION", f'"{VERSION}"')],
        ),
    ],
)
