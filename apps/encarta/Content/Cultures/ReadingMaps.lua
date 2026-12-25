-- Original text. See MediaCredits.md for artwork provenance.
return {
    id = "world-map", category = "Countries & Cultures", subject = "Society", title = "Reading a map",
    question = "How do maps show the world?",
    keywords = "map maps cartography cartographer projection world globe north scale key legend symbol distance Mercator direction",
    image = { path = "encarta/Images/world-map.jpg", caption = "An invented neighbourhood, drawn to scale. The full dashed walk measures five scale bars. The river is blue; crossing the blue line without using the bridge isn't a walking shortcut." },
    hunt = { "On Bridge walk, how far is the dashed route from the library to the park gate?", "Five 100-metre scale bars: 500 metres." },
    related = "rivers",
    sections = {
        { "Why isn't a map just a photograph?",
          "Look at the blue square in our imaginary neighbourhood. It stands for the library. Real libraries aren't usually blue blocks with nothing inside. A mapmaker chose a symbol because it would be easy to spot and left out the bookshelves, the doors and the person at the desk. On this map you're finding the building, not a particular book.",
          "The key, also called a legend, explains what the symbols mean. Find the green dot beside the words Park gate, then find its partner on the map. You've just used a written explanation to interpret a picture. On a different map the same green dot might mean something else, so check the key before setting off." },
        { "How far is the walk across the river?",
          "Start at the library and trace the dashed route to the gate. First you go north, then east across the bridge, then north again. How did you know which way was north? The small arrow marked N tells you. Turning the page would turn the arrow too, but the library and park wouldn't change places.",
          "Now compare each straight stretch with the scale bar. The first is one bar long, the middle is three, and the last is one more. That gives five bars at one hundred metres each: a five-hundred-metre walk. A straight line between the two symbols would be shorter. Unfortunately, it wouldn't tell you where to cross the river." },
        { "Can the whole Earth fit on a flat sheet?",
          "Imagine trying to smooth an orange peel into one flat, unbroken piece. Some parts have to tear, stretch or wrinkle. Making a flat map of a curved planet presents a related problem. Mapmakers use a mathematical rule called a projection to put places on a sheet or screen. Every world projection distorts something.",
          "One projection can preserve relative areas: a country with twice the land area of another will cover twice as much paper. A different projection can keep the local shapes of coastlines but make regions near the poles look much too large. A globe avoids the need to flatten the surface, though it still leaves details out and scales every country down." },
        { "What would you keep if the map were for somebody else?",
          "Suppose the librarian wants to find a water leak, not take a walk. A map of underground pipes might be more useful than our tidy route. Someone arriving by bus would want stops. A visitor using a wheelchair might need kerbs, gradients and step-free entrances. Missing information can matter more than how attractive the drawing is.",
          "Try drawing a map to one place you often visit. Give it a title that says what it helps someone do, then choose just three symbols. Hand it to someone who hasn't watched you draw. If they can use the key, orient the page and follow a sensible route, your little map has done a real job." },
    },
    sources = {
        "https://www.usgs.gov/educational-resources/topographic-map-symbols",
        "https://www.usgs.gov/centers/cegis/science/cartographic-representation",
        "https://www.usgs.gov/faqs/how-are-different-map-projections-used",
    },
}
