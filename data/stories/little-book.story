# Little Book - a small branching story, sketched out.
#
# This skeleton exists so the whole machine is visible: scenes, a picture, one
# thing picked up (the bag), choices, and two endings. Write your own scenes in
# the same shape - text can be as long as you like, it wraps.
#
# Check your work with:
#   tools/story.py data/stories/little-book.story
# The format is described in docs/stories.md.

:: start
@art bedroom
It is seven on a Saturday.
Mum has left for work.
Leo's door is shut.
- Knock on door -> door
- Make toast -> kitchen

:: door
@art hall
You knock twice. Leo opens it,
hair like a nest. He wants
breakfast. Now.
- Help him dress -> up
- Make toast -> kitchen

:: up
@art brother
Leo grins and pulls on his
socks. He is six. He is slow.
- Tie his shoes -> shoes

:: shoes
@art brother
You tie them. He hops out
like a frog made of elbows.
He is hungry.
- To the kitchen -> kitchen

:: kitchen
@art kitchen
@take toast
The toaster pops. Warm toast
smells like the whole weekend.
- Give him toast [toast] -> toast
- Eat it -> eaten

:: toast
@art brother
Leo takes the toast in both
hands. Crumbs fall like snow.
- Sit with him -> sit
- Get your bag -> ready

:: ready
@art bag
You pack your bag. He watches
from the doorway, half toast,
half boy.
- Sit with him -> sit

:: sit
@art kitchen
You sit on the floor. He talks
about dinosaurs with his mouth
full. The morning is yours.

:: eaten
@art kitchen
You eat it at the counter. Leo
shouts from his room. He will
have to sort himself out.
- Make another -> toast
- Leave him be -> quiet

:: quiet
@art hall
You leave him be. Half an hour
later he is still in pyjamas.
Mum will hear about this.
