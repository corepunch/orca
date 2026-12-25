-- Original text. See MediaCredits.md for artwork provenance.
return {
    id = "electricity", category = "Science", subject = "Force & Energy", title = "The Little Gap That Goes Dark",
    question = "Why does one break in a circuit put out the whole lamp?",
    keywords = "electricity current circuit charge electrons cell battery bulb lamp switch conductor energy flashlight",
    image = { path = "encarta/Images/electricity.jpg", caption = "Compare the two diagrams. The switch is the only thing that changes. Trace the wire around each loop; the two different lines on the left stand for the two terminals of one cell." },
    hunt = { "I open a gap without removing the wire, or close the gap so charge can flow around the loop. What am I?", "A switch." },
    related = "static-electricity",
    sections = {
        { "What's missing when the flashlight is off?",
          "A battery-powered flashlight can go dark even though its battery, bulb and wire are still inside the case. In the drawing the little hinged switch makes a gap. Trace from one battery terminal through the lamp with your finger. Can you reach the other terminal without lifting your finger off the line?",
          "A steady electric current needs a complete conducting path. With the switch closed, charge can flow through the wire and the lamp and back through the circuit. With the switch open, charge does not steadily pile up in the bulb waiting for its turn to jump the gap. The interruption matters to the loop as a whole." },
        { "Is current the same thing as energy?",
          "Electric charge is a property of matter. Electrons carry negative charge. In a metal wire some electrons are free to shift through the material. Electric current tells us how much charge passes a chosen point each second. It is not a particular jarful of energy that starts at the battery and disappears at the bulb.",
          "The bulb changes electrical energy into light and heat. Charge isn't used up to make the light. In this simple circuit, once the current is steady, the same amount of charge per second flows through the wire on either side of the bulb. A count of charge crossing a line and a measurement of transferred energy answer different questions. Think of passing checkpoints, not losing passengers at every stop." },
        { "What is the battery doing?",
          "A cell stores energy in chemicals. Reactions at its two electrodes make it possible to maintain a difference in electric potential between its terminals. That rather long expression describes something useful: when a suitable path connects the terminals, the cell can transfer energy to the rest of the circuit.",
          "Everyday speech calls a single cell a battery, too. Whichever word is on the packet, it does not hold a supply of already glowing light. Chemical energy changes as the flashlight runs. When a cell can no longer maintain the required conditions under load, the bulb dims or goes out even though the wire itself still contains electrons." },
        { "Does one electron race around first?",
          "Think about how quickly a flashlight responds to its switch. It's tempting to imagine the first electron sprinting all the way from the battery to the bulb to announce the news. But the wire near the bulb already contains mobile electrons, just as the wire near the battery does.",
          "When the circuit changes, an electric influence travels through the system very quickly. The average drift of individual electrons along a metal wire is much slower. A lamp can therefore respond promptly without waiting for one particular traveler to make a complete tour. Our diagram shows only a small cell and lamp. Household outlets are not a place to try circuit experiments." },
    },
    sources = {
        "https://openstax.org/books/college-physics-2e/pages/20-1-current",
        "https://www.energy.gov/science/doe-explainsbatteries",
    },
}
