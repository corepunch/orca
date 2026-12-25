-- Original text and original editable gear illustration: Tools/Artwork/gears.svg.
return {
    id = "gears", category = "Science", subject = "Force & Energy", title = "Gears",
    question = "How do gears turn?",
    keywords = "gear gears wheel teeth cog axle turn rotation machine speed direction torque idler clock",
    image = { path = "encarta/Images/gears.jpg", caption = "Start at one tooth and count around each wheel. The gold gear has twelve teeth and the green gear has twenty-four. At the spot where they mesh, one tooth enters a gap, not another tooth." },
    hunt = { "What toothed wheel can turn a second wheel by fitting its teeth into the other wheel's gaps?", "Two meshing gears pass a turn from one axle to another." },
    related = "pulleys",
    sections = {
        { "What happens at the place where two wheels touch?",
          "Imagine two smooth jar lids lying flat beside each other. Turn one. If the rims grip, the other lid turns too. But press too lightly and they slip past each other. A gear has a ring of teeth around it. The teeth of its neighbor fit in the spaces between them. The pair does not have to rely only on the surfaces gripping.",
          "Look at the two wheels in the drawing. Turn the gold one as if it were the hands of a clock. Its right edge moves down, pushing the left edge of the green wheel down too. Follow that green edge around its own center. The green wheel must turn the other way! The same downward push makes two opposite turns." },
        { "Can a small wheel make a bigger one go all the way around?",
          "Yes, but count the teeth it has to send past the meeting point. One complete turn of the gold wheel carries twelve teeth past. Each one moves the green wheel on by one tooth. After those twelve pushes, only twelve of green's twenty-four teeth have passed the meeting point. It has made half a turn.",
          "Turn the gold wheel a second time and the other twelve teeth pass. The green wheel is back where it started. You can work the puzzle backward too. Use the big wheel to drive the small one. A single turn of twenty-four teeth now sends twenty-four gaps of the little wheel past the meeting point. That takes two whole turns of the little wheel." },
        { "If the bigger wheel is slower, what do you gain?",
          "Imagine fixing a little winding drum to the big wheel's axle. A cord wraps around the drum and lifts a toy bucket. Driving the small gear quickly makes the drum turn more slowly, but the big axle can supply a stronger twisting effect. Engineers call that twist torque. This is useful if the bucket is heavy and you are in no hurry.",
          "The wheels have not invented extra energy. On the way up, the bucket moves less for each turn of your handle than it would with a faster drum of the same size. In a real machine some of your effort also goes into friction. Gears let you trade speed for twist, or twist for speed. They don't give you both for nothing." },
        { "Can the last wheel turn the same way as the first?",
          "Start with a row of three gears that mesh along their outside edges. Turn the first clockwise. The middle one turns the opposite way. It makes the third turn the opposite way again. Two changes bring you back to the original direction. The middle wheel also lets the first and last axles sit farther apart.",
          "There is a surprise if all three wheels have their own separate axles. One tooth passing into the middle wheel means one tooth must pass out of it at the next meeting point. Its size does not change the final ratio. You can predict how many turns the last wheel makes by counting the teeth on the first and last alone." },
    },
    sources = {
        "https://www.teachengineering.org/activities/nyu_getingear_activity1",
        "https://www.teachengineering.org/lessons/umo_challenges_lesson02",
    },
}
