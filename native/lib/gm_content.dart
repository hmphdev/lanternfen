/// Authored content, independent of the model prompt and function definitions.
/// Sites describe facts the native world actually exposes, not new geometry.
enum Site { bank, shallows, waymark }

typedef EncounterChoice = ({String label, String result});
typedef Encounter = ({
  String title,
  String hook,
  String opening,
  Site site,
  Map<String, EncounterChoice> choices,
});

const encounters = <String, Encounter>{
  'rope_end': (
    title: 'Rope end',
    hook: 'A severed rope on dry ground. A quiet mystery, without an NPC.',
    site: Site.bank,
    opening:
        'One end of a rope has been tied around a stone. The other end is cut.',
    choices: {
      'inspect': (
        label: 'Look at the cut',
        result:
            'The strands are all the same length. Whatever cut it was sharp.',
      ),
      'leave': (label: 'Leave it', result: 'You leave the rope where it is.'),
    },
  ),
  'waterline': (
    title: 'Waterline',
    hook: 'Evidence of high water in a shallow channel.',
    site: Site.shallows,
    opening: 'A strip of cloth is caught in a branch above the water.',
    choices: {
      'inspect': (
        label: 'Look closer',
        result:
            'There’s river silt in the folds. The water was up here recently.',
      ),
      'leave': (
        label: 'Leave it',
        result: 'You leave the cloth on the branch.',
      ),
    },
  ),
  'lamp_cup': (
    title: 'Lamp cup',
    hook: 'Signs of maintenance at an optional waymark.',
    site: Site.waymark,
    opening: 'Someone has set a spare brass cup beside the waymark.',
    choices: {
      'inspect': (
        label: 'Turn it over',
        result:
            'There’s an old crack in the rim. Somebody soldered it from both sides.',
      ),
      'leave': (
        label: 'Leave it',
        result: 'You leave the spare where it belongs.',
      ),
    },
  ),
};
