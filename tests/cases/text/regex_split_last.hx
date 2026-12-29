class Main { static function main() { for (s in ["é", "aé", "éa", "a", "", "é,é"]) trace(~/^/.split(s), ~/$/.split(s), ~/,/.split(s), ~/,/g.split(s)); trace(~/^/.split("é").length); } }
