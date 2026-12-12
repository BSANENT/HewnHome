# Product catalogs

HewnHome ships with a starter set of siding and roofing products:

- James Hardie HardiePlank, HardiePanel and HardieShingle, in the ColorPlus colours.
- LP SmartSide lap, panel and shakes, in the ExpertFinish colours.
- Diamond Kote RigidStack lap and shakes and board-and-batten panels, in the solid and DuoBlend colours.
- GAF Timberline HDZ and Owens Corning Duration shingles.

Choose one under **Finishes… > Siding product** or **Roofing product**. The product's exposure is used to draw the 3D view and the elevations. Its coverage sets how many pieces go on the materials list, and its price goes into the cost estimate. Its colour names show up in the notes.

Colours on screen are close matches only. Check a real sample before you order. Prices are typical starting points, and you can change them in Costs.

## Adding a catalog

Use **File > Add product catalog…** and pick a JSON file. HewnHome keeps a copy, so the catalog loads every time the app starts. A product with the same `id` as one already loaded replaces it, which is how you update a price list.

The file can be either an array of products or an object shaped like `{"products": [...]}`:

```json
[
  {
    "id": "acme-lap-8",
    "brand": "Acme",
    "line": "Lap siding",
    "name": "Woodgrain, 8\" x 16'",
    "part": "siding",
    "kind": "fiber-cement-lap",
    "exposureIn": 7,
    "boardSpacingIn": 0,
    "unit": "pcs",
    "coverageSqFt": 9.33,
    "price": 31.50,
    "note": "7\" exposure",
    "colors": [{"name": "Harbor Gray", "hex": "#6f7477"}]
  }
]
```

- `part` is `siding` or `roofing`.
- For siding, `kind` is one of `fiber-cement-lap`, `vinyl-lap`, `board-and-batten`, `cedar-shingle`, `stucco` or `brick`. These set how the product is drawn and what accessories it needs.
- For roofing, `kind` is one of `asphalt-shingle`, `standing-seam-metal` or `concrete-tile`.
- `coverageSqFt` is the area one `unit` covers once it is installed.
