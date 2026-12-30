"""Synthetic training data for the on-device model.

Every example is (tokens, per-token slot tag, intent, known-name flag). Slots are marked in the
templates with {n}ame {m}=second name {t}ext {q}uery {d}=number {u}nit.
"""
import random, re

INTENTS = ["open_app","close_app","list_files","read_file","write_file","append_file","delete_file",
 "rename_file","search_files","list_processes","system_status","undo","remind","create_agent",
 "remove_agent","set_sky","show_journal","help","greet","calc","time","fix_app","make_app","other",
 "about","thanks","boost_app","slow_app"]
TAGS = ["O","NAME","NAME2","TEXT","QUERY","NUM","UNIT"]
SLOT = {"n":"NAME","m":"NAME2","t":"TEXT","q":"QUERY","d":"NUM","u":"UNIT"}
TOKEN = re.compile(r"[A-Za-z0-9][A-Za-z0-9._'\-]*|[^\sA-Za-z0-9]")

def tokenize(s):
    out=[]
    for m in TOKEN.finditer(s):
        a,b=m.span(); w=m.group()
        while len(w)>1 and w[-1] in "._'-": w=w[:-1]; b-=1     # trailing punctuation is its own token
        out.append((w,a,b))
        for k in range(b,m.end()): out.append((s[k],k,k+1))
    return out

APPS="snake clock sketch leak spin calculator pong timer paint tetris notes todo weather piano maze breakout counter calendar stopwatch hogger mines dice".split()
SYSW="files activity journal".split()
STEM="notes todo shopping groceries ideas diary plan budget recipes journal letter report draft meeting trip packing list homework poem song resume contacts books movies goals project research agenda invoice garden workout passwords birthdays essay story log readme names wishlist homework2 menu chores summary".split()
EXT=["",".txt",".md",".ql",".log","",""]
SYL="ba ko ri ta mu ne lo sha vi zen tor pel qu ard im os el fa gro dy".split()
SKIES="noon night dusk day dark light evening morning yellow red blue black sunset midnight".split()
UNITS="second seconds minute minutes hour hours min mins sec secs s m h hr hrs day days".split()
CONTENT="""milk and eggs|call the dentist|the wifi password is maple42|remember to water the plants|buy bread, butter and jam
hello world|dear anna, thank you for the lovely gift|meeting moved to friday at 3|pay rent|ideas for the garden|I went for a long walk today
book flights to lisbon|the quick brown fox|project deadline is march 5|check the oven|pick up the kids at four|2 cups flour, 1 cup sugar
finish chapter three|ask sam about the invoice|new tyres for the bike|be kind|apples|coffee|a list of things to do|send the report to maria
clean the kitchen and do the laundry|gate code 4471|happy birthday|the train leaves at 9:40|try the new ramen place|nothing much happened
todo: fix the fence|water, tent, torch and matches|lunch with priya|my favourite colour is green|return library books|renew passport""".replace("\n","|").split("|")
REM="stretch|take a break|call mum|call mom|check the oven|drink water|go to bed|take the bread out|join the meeting|stand up|pay rent|leave for the train|feed the cat|turn off the stove|take my medicine|email sam|move the car|walk the dog|save my work|look away from the screen|water the plants|pick up the laundry".split("|")
TASK="check memory|check the memory and tell me if it is high|save a list of running programs|tell me the time|write the memory use to stats.txt|look at what is running|check for new files|remind me to breathe|append the time to log.txt|tell me how the system is doing|watch the cpu|list my files|check the system status|note the memory in health.txt|say hello|check what is running and warn me".split("|")
QUERY="milk|wifi password|dentist|groceries|birthday|the meeting|rent|flights|lisbon|invoice|snake|garden ideas|recipe|train times|passport|sam|gate code|deadline|ramen|anna|sugar|the word budget|my trip to rome|car insurance|tyres".split("|")
MAKE="pong game|calculator|to-do list app|tetris clone|drawing program|tip calculator|clock with a second hand|space shooter|breakout game|colour picker|metronome|bouncing ball demo|game where you catch falling apples|unit converter|dice roller|memory card game|maze generator|typing test|pomodoro timer|piano|starfield|flappy bird|minesweeper game|little habit tracker|chess board|countdown to new year|fireworks animation|random password generator|game of life|quiz about planets".split("|")
OTHER="""what is the capital of france|who wrote hamlet|why is the sky blue|explain quantum computing simply|how do planes fly|tell me a joke|write me a poem about rain
translate good morning into spanish|what should i cook tonight|summarise my notes|summarize everything in my diary|read all my files and tell me what matters
which of my files are about money|turn my shopping list into a table|organise my files|clean up my files|sort my todo by importance|plan a trip to rome for three days
is it going to rain tomorrow|how old is the universe|give me five ideas for a birthday present|write a letter to my landlord about the broken heater and save it
compare notes.txt and ideas.txt|proofread my letter|make my essay shorter|what does this error mean|how do i learn to code|what is love
who won the world cup in 1998|help me decide between two jobs|draft an email to my boss asking for a day off|teach me about black holes|what is the meaning of life
convert this recipe to metric|find mistakes in snake.ql|explain how snake.ql works|make snake faster|change the colour of the snake to blue|add a score to pong
write a story about a rook|count the words in my essay|merge my two lists|which program uses the most memory and why|what did i write about last week
recommend a book|what's a good name for a cat|how many people live in japan|define entropy|play some music|send an email to sam|browse the web|connect to wifi
should i learn rust or go|what is the difference between a virus and a bacterium|make a plan for my week and save it|rewrite the poem so it rhymes
translate my letter to french|tell me about ravens|do my homework|what is machine learning|who are you talking to|asdf qwer zxcv|blah|hmm|banana|purple monkey dishwasher
take all files with a list in them and combine them|if i have a todo file show it otherwise make one|look through my files for anything overdue and make a summary
what time is it in tokyo|how far is the moon|how long does it take to boil an egg|write three haiku and put each in its own file|do you like birds
is snake a good game|why did the program stop|what is a kernel|how does this operating system work inside|are you conscious|can you see my screen|what's in the news today
make the text in my poem all lower case|fix the spelling in my diary|explain my budget to me|what is my most recent idea|give me a quiz about history
how do i get better at chess|write a program that prints primes and explain it|suggest a workout|describe a sunset|tell me a bedtime story|what is 5g""".replace("\n","|").split("|")
O_SUBJ="photosynthesis|the roman empire|inflation|jazz|gravity|octopuses|bitcoin|vitamin d|the french revolution|dna|volcanoes|sourdough|climate change|my back pain|calculus|democracy|penguins|black coffee|time zones|electric cars|tax returns|meditation|the stock market|dreams|dinosaurs".split("|")
O_T=["explain {s}","tell me about {s}","what is {s}","how does {s} work","why is {s} important","write an essay about {s}","give me facts about {s}","write a short note explaining {s} and save it","who discovered {s}","what do you think about {s}","summarise {s} in two lines","teach me {s}","is {s} good for you","what are the causes of {s}","make a list of ten things about {s}"]
NUMW="one two three four five six seven eight nine ten twelve fifteen twenty thirty forty five sixty a an half".split()

T={
"open_app":["open {n}","launch {n}","start {n}","run {n}","open the {n} app","start the {n} program","play {n}","i want to play {n}","bring up {n}","fire up {n}","can i see the {n}","open up {n}","run the program {n}","let me play {n}","load {n}","start up {n}","open app {n}","i'd like to use {n}","show me the {n} app","let's play {n}","{n} please","launch the {n} game"],
"close_app":["close {n}","quit {n}","stop {n}","kill {n}","exit {n}","close the {n} app","end {n}","terminate {n}","shut {n}","shut down {n}","stop the {n} program","get rid of the {n} window","i'm done with {n}","close the {n} window","stop running {n}","force quit {n}","turn off {n}","make {n} stop"],
"list_files":["list files","show my files","what files do i have","list my files","show files","show me all files","what's on the disk","ls","dir","files","what documents do i have","show everything i saved","list all documents","which files are there","open the file list","browse files","what have i got saved","see my files","show me my documents","what is stored here"],
"read_file":["read {n}","show me {n}","open the file {n}","what's in {n}","what does {n} say","cat {n}","display {n}","show the contents of {n}","print {n}","view {n}","read me the {n} file","open file {n}","let me see {n}","what is in the {n} file","read out {n}","show {n}","what did i write in {n}","open my {n} file","edit {n}","edit the file {n}","let me edit {n}"],
"write_file":["write {t} to {n}","save {t} in {n}","create a file called {n} with {t}","make a file named {n} that says {t}","create {n} with {t}","write {t} into {n}","make a new file {n} containing {t}","save {t} as {n}","new file {n}","create a file called {n}","make a file called {n}","create an empty file {n}","put {t} in a new file called {n}","write a file {n} saying {t}","store {t} in {n}","create a note called {n} : {t}","start a file {n} with {t}","make a note {n} saying {t}","save a note called {n} with the text {t}","create {n} : {t}","make {n} with the words {t}","note down {t} in a file called {n}"],
"append_file":["add {t} to {n}","append {t} to {n}","put {t} on my {n} list","add {t} to my {n}","add {t} to the {n} file","also write {t} in {n}","add a line to {n} : {t}","add {t} to the end of {n}","put {t} at the bottom of {n}","append to {n} : {t}","add the line {t} to {n}","stick {t} on the {n} list","include {t} in {n} too","add {t} on {n}","tack {t} onto {n}","in {n} add {t}"],
"delete_file":["delete {n}","remove {n}","remove the file {n}","erase {n}","delete the {n} file","rm {n}","trash {n}","throw away {n}","get rid of the file {n}","delete my {n}","bin {n}","wipe {n}","i don't need {n} anymore","throw {n} in the bin","delete file {n}"],
"rename_file":["rename {n} to {m}","rename the file {n} to {m}","change the name of {n} to {m}","mv {n} {m}","call {n} {m} instead","rename {n} as {m}","move {n} to {m}","give {n} the name {m}","change {n} 's name to {m}","{n} should be called {m}"],
"search_files":["find {q}","search for {q}","look for {q}","which file mentions {q}","where did i write about {q}","search my files for {q}","find the file about {q}","find files with {q}","grep {q}","do i have anything about {q}","where is {q}","find my note about {q}","search {q}","which file has {q} in it","look up {q} in my files","where did i put {q}","find anything that mentions {q}","in which file is {q}","find the one with {q}","what did i save about {q}"],
"list_processes":["what is running","what's running","list processes","show running programs","ps","top","which apps are open","what programs are running","show processes","show activity","open the activity monitor","what is using the cpu","what's eating my memory","list running apps","which programs are using memory","show me what's running right now","what's open","task manager","running programs"],
"system_status":["how is the system doing","system status","status","how much memory is free","how much memory is left","how's the computer","is everything ok","memory usage","cpu usage","how busy is the machine","uptime","how long have you been running","health check","how are things","is the system healthy","how much ram do i have","check the system","how much space is left","give me a status report","is anything wrong"],
"undo":["undo","undo that","undo the last thing","revert that","put it back","take that back","go back","that was a mistake","undo last change","reverse that","oops undo","restore the file you deleted","i didn't mean that","bring it back","undo what you just did","revert the last change","cancel that change"],
"remind":["remind me in {d} {u} to {t}","remind me to {t} in {d} {u}","in {d} {u} remind me to {t}","set a reminder to {t} in {d} {u}","tell me to {t} in {d} {u}","in {d} {u} tell me to {t}","set a timer for {d} {u}","timer {d} {u}","wake me in {d} {u}","alert me in {d} {u} to {t}","nudge me in {d} {u} to {t}","{d} {u} timer","ping me in {d} {u} about {t}","remind me about {t} in {d} {u}","don't let me forget to {t} in {d} {u}","start a {d} {u} timer"],
"create_agent":["every {d} {u} {t}","{t} every {d} {u}","create an agent to {t} every {d} {u}","make an agent that will {t} every {d} {u}","set up an agent to {t} every {d} {u}","every {u} {t}","{t} every {u}","start an agent that will {t} each {u}","each {u} {t}","have an agent {t} every {d} {u}","i want an agent to {t} every {d} {u}","keep doing this every {d} {u} : {t}","hire an agent to {t} every {u}","schedule {t} every {d} {u}","repeat every {d} {u} : {t}","new agent : every {d} {u} {t}"],
"remove_agent":["remove the agent {n}","stop the agent {n}","dismiss {n} agent","fire the agent {n}","delete agent {n}","cancel the agent {n}","stop the {n} agent","dismiss the agent {n}","get rid of the {n} agent","retire agent {n}","remove all agents","stop all agents","dismiss agent {n}","send agent {n} home","kill the agent {n}","let agent {n} go"],
"set_sky":["set the sky to {n}","change the theme to {n}","make it {n}","{n} mode","{n} theme","switch to {n} mode","change the background to {n}","make the sky {n}","turn on {n} mode","make the desktop {n}","change the wallpaper to {n}","use the {n} theme","i want a {n} background","set background {n}","go {n}"],
"show_journal":["what did you do","what have you done","show the journal","show the log","show me your actions","what have the agents been doing","history","show history","what happened","what changed","audit log","open the journal","list what you changed","what did the agents do today","show recent actions","why did you do that","what did you change"],
"help":["help","what can you do","what can i say","how do i use this","show commands","help me","what are you able to do","commands","give me some examples","how does this work","i'm lost","what now","instructions","show me what you can do","list commands","man","what can i ask"],
"greet":["hi","hello","hey","hey there","good morning","good evening","good afternoon","yo","hello rook","hiya","greetings","howdy","hi there","sup","morning"],
"thanks":["thanks","thank you","cheers","great","nice","perfect","good job","well done","awesome","ok thanks","thank you so much","ta","lovely","cool","ok","okay","got it","great work"],
"calc":["what is {t}","calculate {t}","{t}","how much is {t}","compute {t}","what's {t}","{t} = ?","work out {t}","calc {t}","solve {t}","tell me what {t} is"],
"time":["what time is it","what's the time","time","tell me the time","current time","what is the date","what day is it","date","clock time please","do you have the time","what's today's date","time please","what time is it now","today's date"],
"fix_app":["fix {n}","repair {n}","debug {n}","fix the {n} app","{n} is broken","{n} crashed","{n} doesn't work","mend {n}","fix the bug in {n}","why does {n} crash , fix it","repair the {n} program","make {n} work again","{n} keeps crashing"],
"make_app":["make me a {t}","build a {t}","create a {t}","write a program for a {t}","make a {t}","code a {t}","i want a {t}","build me a {t}","write me a {t}","can you make a {t}","program a {t}","create an app : {t}","make an app that is a {t}","design a {t}","develop a {t}","write a {t}","i need a {t}","build an app : {t}","generate a {t}","make a new app , a {t}"],
"about":["who are you","what are you","what is this","what is rookery","what's your name","tell me about yourself","introduce yourself","what os is this","who made you","are you an ai","which agents are there","who are the agents","what agents do you have","list the agents","show me the agents","are you human","what system is this"],
"boost_app":["speed up {n}","make {n} faster priority","give {n} more cpu","prioritise {n}","prioritize {n}","boost {n}","raise the priority of {n}","give {n} more power","let {n} use more cpu","{n} needs more cpu","make {n} high priority"],
"slow_app":["slow down {n}","give {n} less cpu","throttle {n}","lower the priority of {n}","make {n} low priority","limit {n}","{n} is hogging the cpu","reduce the priority of {n}","deprioritise {n}","{n} is using too much cpu","calm {n} down"],
}
MORE={
"open_app":["{n}","get {n} going","put {n} on the screen","pop open {n}","can we play {n}","i feel like playing {n}","time for some {n}","{n} , let us play","switch to {n}","go to {n}"],
"close_app":["get {n} off the screen","take {n} away","hide {n}","make {n} go away","enough {n}","{n} can go now","finish {n}","put {n} away"],
"list_files":["is anything stored here","what have i made","do i have any files","anything on the disk","give me a list of my files","what notes do i have"],
"search_files":["where did i mention {q}","which note has {q}","find everything on {q}","did i ever write about {q}","is there a file about {q}","any notes on {q}","which document talks about {q}","where did i write down {q}","which note says {q}"],
"show_journal":["what have you been doing","what were you up to","what did you just do","what have you changed today","show me what the agents did","tell me what you did","what have the agents been up to lately","what went on while i was away"],
"help":["what should i type","i am not sure what to say","what do i do","i don't know how to use this","how do i start","what are my options","what kinds of things can you do","where do i begin"],
"thanks":["thanks a bunch","many thanks","thank you very much","brilliant","excellent","that's great","that is all","much appreciated","thanks a million","nice one","well played"],
"about":["what agents live here","who else is in here","how many agents are there","tell me about the agents","which agents are running","what is an agent","what do the agents do"],
"make_app":["build a simple {t}","make me a little {t}","create a basic {t}","can you build me a nice {t}","make a small {t} app","i would like a {t}","write a small {t} program","make a new {t}","build a tiny {t} for me","code me up a {t}"],
"open_app2":[],
"system_status":["is the computer healthy","how much memory do i have left","are we running low on memory","is it running well","how long has it been up","how is everything running","any problems"],
"undo":["please reverse the last change","can you put that back","bring back that file","i made a mistake","oops","put it back how it was","reverse what you did","restore it"],
"other":["summarise {n}","shorten {n}","translate {n} into french","rewrite {n} so it is friendlier","make {n} two player","explain {n} to me","what is wrong with {n}","turn {n} into a poem","proofread {n}","check the spelling in {n}","make {n} easier","add sound to {n}","change the colours in {n}","compare {n} and {n}","combine {n} and {n} into one file","what are the main points of {n}","make the text in {n} shorter","is there anything urgent in {n}","improve {n}","count the words in {n}","write a poem about {q} and save it as {n}","write a story about {q} and put it in {n}","write a haiku about {q} and save it","how tall is {q}","how big is {q}","how old is {q}","how fast is {q}","why do {q} do that","why does {q} happen","where is {q} in the world","who is {q}","when was {q} invented","what do you know about {q}","tell me something about {q}","is {q} a good idea","read {n} and tell me what to do first","sort the lines in {n}","find the total in {n}"],
}
for k,v in MORE.items():
    if k in T: T[k]=T[k]+v
    elif k=="other": T_OTHER=v
OQ=QUERY+O_SUBJ+"cats|dogs|mount fuji|the eiffel tower|a cheetah|the sun|napoleon|marie curie|the internet|bridges|winter|autumn leaves|the sea|london|the amazon river|whales|a giraffe|glass|cheese|trains".split("|")
ADJ=["","","","simple ","little ","basic ","small ","fun ","nice ","two player ","colourful "]
MORE2={
"open_app":["fetch me {n}","load up {n}","could i have {n}","get {n} up","i want {n}","pull up {n}"],"close_app":["no more {n}","ditch {n}","ditch the {n} window","that's enough {n}","i am finished with {n}","put {n} to bed"],
"list_files":["pull up my files","are there files here","are there any files on this computer","open my files","let me see what is saved","bring up my documents"],
"read_file":["open up {n} so i can read it","what's written in {n}","let me look at {n}","open {n} so i can see it","pull up {n}","what have i got in {n}","can i see {n}","go through {n} with me"],
"search_files":["which of my notes mentions {q}","which of my files has {q}","search everything for {q}","where's my note on {q}","does anything mention {q}","is {q} in any of my files","which of my files talk about {q}"],
"write_file":["jot down {t} in a file called {n}","write down {t} in {n}","start a new file named {n} containing {t}","make a note called {n} saying {t}","make a note called {n} that says {t}","create a note {n} with {t}","save the text {t} as {n}","make a file {n} and write {t} in it","new note called {n} saying {t}","make a note called {n}"],
"append_file":["also put {t} on {n}","put {t} on {n}","write {t} at the end of {n}"],
"list_processes":["show the programs that are open","what is eating the memory","which programs are open","what is hogging the cpu"],
"system_status":["is there enough memory","do we have enough memory","give me the system health","how healthy is the system","is the memory full"],
"rename_file":["{n} should now be called {m}","from now on call {n} {m}"],"create_agent":["check the system every {d} {u}","have someone {t} every {d} {u}"],"remove_agent":["let the agent {n} go","i don't need agent {n} any more"],
"boost_app":["prioritise {n} over the rest","put {n} first","let {n} have more of the processor"],"slow_app":["{n} uses too much cpu","rein in {n}","{n} is slowing everything down"],
"make_app":["make me a {t} app","write me a {t} game","build an app that shows {t}","make an app for {t}","make a program that draws {t}","create a {t} game","build me an app which does {t}","i need an app for {t}"],
"fix_app":["{n} is broken , can you repair it","{n} has a bug , fix it"]}
for k,v in MORE2.items(): T[k]=T[k]+v
OTHER+="how many legs does a spider have|who painted the starry night|draft a thank you card to my aunt|write a limerick about soup|is my list realistic|make snake slower|how many bones are in the body|what should i wear tomorrow|draft a note to my teacher|how many planets are there|why did the ship sink|how many days until spring".split("|")
CORP=[x.split() for x in CONTENT+OTHER+REM+TASK+[t.replace("{s}","rain") for t in O_T]+"it works|this is only a test|we are all here|she said no|he is at home|they were late again|nothing to see|remember me|do not touch|all of this is mine|to be or not to be|you did it|that was easy|one more thing|see you there|this is the end|not today|my name is alex|it was a dark night|oats and pears|what a day".split("|")]
def words(lo,hi):
    c=random.choice(CORP); n=random.randint(lo,hi); i=random.randrange(max(1,len(c)-n+1)); return " ".join(c[i:i+n])
WORDS=sorted({w for c in CORP for w in c if w.isalpha() and len(w)>2})
PRE=["","","","","","","please ","can you ","could you ","hey rook ","rook , ","hey , ","ok ","i want you to ","would you ","can you please ","now ","hey rook , can you ","pls ","go ahead and ","rook "]
POST=["","","","","","",""," please"," ."," for me"," now"," !"," thanks"," ?"," pls"," right now"]
NOPRE={"greet","thanks","calc","about","help","time"}

def rname(kind):
    if kind=="app":
        r=random.random()
        if r<.75: return random.choice(APPS)
        if r<.83: return random.choice(SYSW)
        return "".join(random.choices(SYL,k=random.choice([2,2,3])))+random.choice(["",".ql"])
    r=random.random()
    if r<.55: b=random.choice(STEM)
    elif r<.72: b=random.choice(WORDS)
    elif r<.8: b=random.choice(STEM)+random.choice("-_")+random.choice(STEM)
    else: b="".join(random.choices(SYL,k=random.choice([2,3])))
    if random.random()<.08: b+=str(random.randint(1,40))
    return b+random.choice(EXT)
def num():
    r=random.random()
    if r<.8: return str(random.choice([1,2,3,5,10,15,20,25,30,45,60,90,random.randint(1,200)]))
    return random.choice(NUMW)
def expr():
    n=random.choice([2,2,2,3,3,4]); f=lambda:str(random.choice([random.randint(0,12),random.randint(0,999),round(random.random()*50,1)]))
    s=f()
    sp=random.choice([" ",""," "])
    for _ in range(n-1):
        op=random.choice(["+","-","*","/","x","plus","minus","times","divided by","+","*"])
        q=" " if op[0].isalpha() else sp
        s+=q+op+q+f()
    if random.random()<.15: s="( "+s+" ) * "+f()
    if random.random()<.08: s=f()+"% of "+f()
    return s
def content():
    r=random.random()
    if r<.45: c=words(1,9)
    elif r<.7: c=random.choice(CONTENT)
    elif r<.8: c=random.choice(QUERY)
    elif r<.9: c=random.choice(REM)
    else: c=" ".join(random.choices(" ".join(CONTENT).split(),k=random.randint(1,7)))
    if random.random()<.22:
        q=random.choice(['"',"'"]); c=q+c.replace("'","")+q
    return c
def typo(w):
    if len(w)<4 or random.random()>.035: return w
    i=random.randrange(1,len(w)-1); r=random.random()
    if r<.4: return w[:i]+w[i+1]+w[i]+w[i+2:]
    if r<.7: return w[:i]+w[i+1:]
    return w[:i]+w[i]+w[i:]

# Commands turned into things that must NOT be carried out: refusals, questions about a command, and
# reports of something already done. Labelled "other", with no slots.
PAST=dict(delete="deleted",remove="removed",erase="erased",close="closed",quit="quit",stop="stopped",exit="left",kill="killed",open="opened",start="started",
 launch="launched",run="ran",rename="renamed",undo="undid",add="added",append="added",put="put",make="made",create="made",write="wrote",save="saved",switch="switched",
 change="changed",set="set",turn="turned",remind="reminded",dismiss="dismissed",boost="boosted",slow="slowed",fix="fixed",repair="repaired",call="renamed",play="played",reverse="reversed",revert="reverted")
NEG=["don't {c}","do not {c}","please don't {c}","dont {c}","never {c}","please never {c}","i don't want you to {c}","you shouldn't {c}","no need to {c}","don't you dare {c}",
 "i never asked you to {c}","i didn't ask you to {c}","i did not say {c}","stop trying to {c}","whatever you do, don't {c}","don't ever {c}","please do not {c} yet","don't {c} just yet","not now, don't {c}","there's no need to {c}"]
ASK=["should i {c}","should we {c}","do i have to {c}","do i need to {c}","how do i {c}","how would i {c}","how can i {c}","is it ok to {c}","is it a good idea to {c}","what happens when i {c}",
 "what if i {c}","what would happen if you {c}","when did i {c}","why would i {c}","did i {c}","did you {c}","did you already {c}","why did you {c}","who told you to {c}","will it hurt if i {c}","is it possible to {c}","am i allowed to {c}","can i {c} without losing anything"]
WHO=["i","i","i","you","you","someone","we","my brother","the computer","somebody","it","she"]
def inert():
    """A command wrapped so that it asks for nothing."""
    while True:
        it=random.choice(["open_app","close_app","write_file","append_file","delete_file","rename_file","undo","remind","create_agent","remove_agent","set_sky","fix_app","boost_app","slow_app"])
        t=random.choice(T[it]); w=t.split()[0]
        if w in PAST: break
    def fill_(m):
        k=m.group(1)
        return {"n":lambda:random.choice(SKIES) if it=="set_sky" else random.choice(["jay","wren","robin","finch","tern","kestrel"]) if it=="remove_agent" else rname("app" if it in("open_app","close_app","fix_app","boost_app","slow_app") else "file"),
                "m":lambda:rname("file"),"t":lambda:random.choice(TASK) if it=="create_agent" else random.choice(REM) if it=="remind" else content(),"q":lambda:random.choice(QUERY),"d":num,"u":lambda:random.choice(UNITS)}[k]()
    c=re.sub(r"\{(\w)\}",fill_,t); r=random.random()
    if r<.42: return random.choice(NEG).replace("{c}",c)
    if r<.72: return random.choice(ASK).replace("{c}",c)+random.choice(["?",""," ?"])
    rest=c[len(w):]
    return random.choice(WHO)+random.choice([" "," "," already "," just "," accidentally "])+PAST[w]+rest+random.choice([""," yesterday"," by accident"," this morning"," by mistake"," last week"," earlier"])

def example():
    it=random.choices(INTENTS,weights=[5.7 if i=="other" else 1.6 if i in("write_file","append_file","make_app","create_agent","search_files","calc","open_app") else 1 for i in INTENTS])[0]
    if it=="other":
        r=random.random()
        if r<.3: t=inert().replace("{","(").replace("}",")")
        elif r<.6: t=random.choice(OTHER)
        elif r<.8: t=random.choice(O_T).replace("{s}",random.choice(OQ))
        else:
            t=random.choice(T_OTHER).replace("{q}",random.choice(OQ))
            while "{n}" in t: t=t.replace("{n}",rname(random.choice(["app","file","file"])),1)
    else: t=random.choice(T[it])
    parts=[(t,"O",0)]
    out=[]; known=[]
    for p in re.split(r"(\{\w\})",t):
        m=re.fullmatch(r"\{(\w)\}",p)
        if not m: out.append((p,"O",0)); continue
        s=m.group(1); k=0
        if s=="n":
            if it=="set_sky": v=random.choice(SKIES)
            elif it=="remove_agent": v=random.choice(["jay","wren","robin","finch","memory","watcher","starling","kestrel","tern","swift"])
            else:
                app=it in("open_app","close_app","fix_app","boost_app","slow_app"); v=rname("app" if app else "file")
                k=random.random()<(.2 if it=="write_file" else .8)
        elif s=="m": v=rname("file")
        elif s=="t": v={"remind":lambda:random.choice(REM) if random.random()<.7 else words(1,5),"create_agent":lambda:random.choice(TASK),"make_app":lambda:random.choice(ADJ)+(random.choice(MAKE) if random.random()<.6 else words(1,3)),"calc":expr}.get(it,content)()
        elif s=="q":
            v=random.choice(QUERY) if random.random()<.6 else words(1,3)
            if random.random()<.15: v='"'+v+'"'
        elif s=="d": v=num()
        elif s=="u":
            v=random.choice(UNITS)
        out.append((v,SLOT[s],k))
    if it not in NOPRE or random.random()<.15:
        out=[(random.choice(PRE),"O",0)]+out+[(random.choice(POST),"O",0)]
    elif random.random()<.3: out.append((random.choice([" ?"," !"," ."," rook"]),"O",0))
    toks=[];tags=[];kn=[]
    for txt,tag,k in out:
        for w,_,_ in tokenize(txt):
            if tag=="O": w=typo(w)
            toks.append(w);tags.append(tag);kn.append(int(k))
    r=random.random()
    if r<.25 and toks: toks[0]=toks[0].capitalize()
    elif r<.28: toks=[w.upper() for w in toks]
    # words that happen to name a file are sometimes flagged even outside a name slot
    kn=[1 if (k or (random.random()<.012)) else 0 for k in kn]
    if not toks: return example()
    return toks[:40],tags[:40],it,kn[:40]
if __name__=="__main__":
    for _ in range(40):
        a,b,c,d=example(); print(c,"|"," ".join(f"{w}/{t}" if t!="O" else w for w,t in zip(a,b)))
