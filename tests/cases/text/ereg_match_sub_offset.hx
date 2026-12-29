class Main { static function main() { var r = ~/a/; trace(r.matchSub("éa éa", 2)); trace(r.matchedPos()); trace(~/é/.matchSub("éa", 0, 1)); } }
