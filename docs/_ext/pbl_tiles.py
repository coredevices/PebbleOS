# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The ``pbl-tiles`` directive, a filterable grid of tiles for the pages
of the page's toctree.

.. code-block:: markdown

    ```{pbl-tiles}
    ```

    ```{toctree}
    :hidden:
    :glob:

    */index
    ```

A page titled ``Name (name)`` becomes a tile named ``name``, described as
``Name``; another page, a tile with its title. The first image of the page
is the tile's picture.
"""

import re

from docutils import nodes
from sphinx.transforms.post_transforms import SphinxPostTransform
from sphinx.util.docutils import SphinxDirective

TITLE = re.compile(r"^(?P<desc>.*?)\s*\((?P<name>[^()]+)\)$")


class pbl_tiles(nodes.General, nodes.Element):
    pass


class TilesDirective(SphinxDirective):
    def run(self):
        return [pbl_tiles()]


def _tile(app, fromdoc, doc):
    env = app.env
    title = env.titles[doc].astext()
    m = TITLE.match(title)

    ref = nodes.reference(
        "", "", internal=True, refuri=app.builder.get_relative_uri(fromdoc, doc)
    )
    pic = nodes.inline(classes=["pbl-tile-pic"])
    img = next(env.get_doctree(doc).findall(nodes.image), None)
    if img is not None:
        pic += nodes.image(uri=img["uri"], candidates={"*": img["uri"]}, alt=title)
    ref += pic
    if m:
        ref += nodes.literal(text=m["name"], classes=["pbl-tile-name"])
        ref += nodes.inline(text=m["desc"], classes=["pbl-tile-desc"])
    else:
        ref += nodes.inline(text=title, classes=["pbl-tile-name"])

    tile = nodes.paragraph(classes=["pbl-tile"])
    tile += ref
    return tile


class TilesTransform(SphinxPostTransform):
    default_priority = 100

    def run(self):
        for node in list(self.document.findall(pbl_tiles)):
            docname = self.env.docname
            grid = nodes.container(classes=["pbl-tile-grid"])
            for doc in self.env.toctree_includes.get(docname, []):
                grid += _tile(self.app, docname, doc)

            out = []
            if self.app.builder.format == "html":
                out.append(
                    nodes.raw(
                        "",
                        '<input type="search" class="pbl-tile-filter" '
                        'placeholder="Filter" aria-label="Filter">',
                        format="html",
                    )
                )
            out.append(grid)
            node.replace_self(out)


def setup(app):
    app.add_node(pbl_tiles)
    app.add_directive("pbl-tiles", TilesDirective)
    app.add_post_transform(TilesTransform)
    app.add_js_file("js/pbl-tiles.js")
    return {"parallel_read_safe": True, "parallel_write_safe": True}
