-- Original text. See MediaCredits.md for the museum seismometer photograph.
return {
    id = "earthquakes", category = "Earth", subject = "Structure of the Earth", title = "Earthquakes",
    question = "Why does the ground shake?",
    keywords = "earthquake tremor fault earthquake waves seismic ground rocks plates seismometer seismograph magnitude epicenter",
    image = { path = "encarta/Images/earthquakes.jpg", caption = "This horizontal seismometer was made for a network of earthquake stations in the early 1960s. Notice the heavy base and the arm above it: a measuring instrument needs parts that can move relative to one another." },
    hunt = { "What sudden event sends seismic waves out from a place where rock slips along a fault?", "An earthquake starts when rock suddenly slips. Its waves carry shaking far beyond that place." },
    related = "volcanoes",
    sections = {
        { "Can solid rock move without feeling soft?",
          "Earth's outer shell is divided into huge moving pieces called plates. They move slowly enough that you cannot watch them creeping while you stand waiting for a bus. But rock on one side of a fault may be moving differently from rock on the other. A fault is a break along which rock has slipped.",
          "Rough parts of the fault can stick. The plates do not stop moving just because one patch is stuck, so rock around that patch changes shape a tiny bit and stores energy. Eventually the stuck part can give way. A movement that took a long time to build up happens in a short time. That sudden slip starts an earthquake." },
        { "Does the rock under my shoe travel from the fault?",
          "Imagine holding one end of a long rope while a friend gives the other end a quick flick. A ripple travels down the rope toward you. A dot of paint on the middle of the rope moves as the ripple passes, but it doesn't run all the way from your friend to your hand. The traveling disturbance and the material carrying it are different.",
          "In an earthquake, waves carry energy through Earth. Each bit of ground can move as a wave passes and set its neighbor moving. This is how someone away from the fault can feel a shake. Near a fault there may also be permanent movement: parts of a fence that used to line up can end up standing beside different neighbors." },
        { "What can a moving instrument measure?",
          "Here is a puzzle. If you tape a pencil to a sheet of paper, then shake the whole sheet, the pencil cannot draw much of a line: it is traveling with the paper. A seismometer needs a comparison. Its frame follows the moving ground. A suspended mass does not instantly follow the frame in quite the same way.",
          "The difference between their motions can be recorded. The result is a wiggly record called a seismogram. The museum instrument in the photograph was designed to sense movement in a horizontal direction. Other instruments can measure up and down as well. A scientist looks at the timing and size of the wiggles, not just at whether the page looks busy." },
        { "Why put instruments in more than one place?",
          "Different kinds of seismic waves travel at different speeds. A fast wave can announce an earthquake before a slower one from the same event arrives. Their arrival times at one station help researchers estimate how far the quake began from that station. But knowing a distance does not by itself tell you which direction to look.",
          "Think of a lost ball that landed ten steps from a tree. You could walk a whole circle around the tree at that distance. A distance from a second landmark narrows the choices. Readings from a network of stations let scientists narrow down where an earthquake started. They can then distinguish its underground starting point from the spot on the surface directly above it, called the epicenter." },
    },
    sources = {
        "https://www.usgs.gov/programs/earthquake-hazards/science-earthquakes",
        "https://earthquake.usgs.gov/earthquakes/events/1906calif/18april/offset.php",
        "https://www.usgs.gov/media/images/a-photo-a-fence",
    },
}
