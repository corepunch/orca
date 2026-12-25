-- Original text. See MediaCredits.md for artwork provenance.
return {
    id = "colors", category = "Science", subject = "Force & Energy", title = "A Yellow Dot Without Yellow Paint",
    question = "Why do a screen and a printer mix different colors?",
    keywords = "colors colours mixing additive subtractive RGB CMYK red green blue cyan magenta yellow pigments printer eyes light",
    image = { path = "encarta/Images/colors.jpg", caption = "Compare the middle overlaps. In the ideal light diagram the center is white. In the ideal ink diagram the center is dark. Real inks and paints do not remove exactly one neat band of wavelengths." },
    hunt = { "I look yellow where two beams meet, though neither beam was yellow. Which two colors of light can do this?", "Red and green." },
    related = "light",
    sections = {
        { "What's special about the yellow on a screen?",
          "Open a picture of a ripe lemon on a color screen. It looks yellow, but a typical display makes that patch with tiny red and green light-producing or light-controlling elements. Seen together from your seat, their light can give a sensation of yellow. There need not be a little yellow lamp behind the lemon.",
          "Most human eyes have three kinds of cone cell involved in daytime color vision. Their sensitivities overlap. Our visual system compares their responses rather than reading a separate meter for every possible wavelength. More than one mixture of light can therefore look the same color. Looking identical to you does not mean two lights contain identical wavelengths." },
        { "What happens where colored spotlights meet?",
          "Start with a wall in a dark room. Shine red light on one patch and green light on another. Where the beams overlap, both reach the wall and some light from both reaches your eyes. The overlap can look yellow. Nothing has removed the red or split the green in half.",
          "In the left drawing, find the spot where red, green and blue all overlap. The strengths can be balanced so the combination looks white. This is additive mixing: you start with little or no light and add more. At an exhibit with three colored lamps, a hand can block just one beam and make a surprisingly colorful shadow." },
        { "Why can't you pour red and green paint together for a bright yellow?",
          "Paint and ink normally aren't sending out their own light. Light falls on the page and some of it comes back. Different pigments absorb different parts of the incoming light. Putting two pigments in the same patch usually leaves fewer parts to return to your eyes, not more.",
          "The right diagram starts with white paper. Ideal cyan ink removes much of the red; ideal yellow removes much of the blue. In their overlap, green light can still return. This is subtractive mixing. Real materials are less tidy than three perfect filters, and printers commonly add black ink to make deep dark areas and clear lettering. Think of the blank margins of a page: they look white without the printer putting white ink on every sheet." },
        { "Why won't the print always match the screen?",
          "Take a printed lemon into a room lit by a strongly colored lamp. Its surface hasn't been repainted, but the available wavelengths have changed and so can its appearance. A screen supplies its own light, so changing the room light doesn't affect it in quite the same way, although reflections still matter.",
          "A few primary lights or inks can produce many colors, but not every color people can see. A printer, a screen and a set of paints each have a different range. When a picture doesn't match, ask what made the light, what it passed through or bounced off, and what finally reached the eye." },
    },
    sources = {
        "https://www.exploratorium.edu/snacks/colored-shadows",
        "https://library.si.edu/exhibition/color-in-a-new-light/science",
        "https://opentextbc.ca/graphicdesign/chapter/colour-science/",
    },
}
