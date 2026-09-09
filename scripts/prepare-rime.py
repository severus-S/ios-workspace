"""由固定的雾凇配置生成可选语法方案，不下载或捆绑语法模型。"""
import copy
from pathlib import Path
import sys
import yaml

root = Path(__file__).resolve().parent.parent
destination = Path(sys.argv[1])
base = yaml.load((root/'work/rime-ice/rime_ice.schema.yaml').read_text(encoding='utf-8'),Loader=yaml.CSafeLoader)
# 个人词汇是独立补充表，继续使用原有的 rime_ice 用户学习库。
base['translator']['dictionary'] = 'gray_ime'
base['translator']['user_dict'] = 'rime_ice'
base['engine']['translators'].insert(0,'table_translator@gray_user_phrases')
base['gray_user_phrases'] = {'dictionary':'','user_dict':'gray_user_phrases','db_class':'stabledb','enable_completion':False,'enable_sentence':False,'initial_quality':99}
destination.mkdir(parents=True,exist_ok=True)
(destination/'rime_ice.schema.yaml').write_text(yaml.safe_dump(base,allow_unicode=True,sort_keys=False),encoding='utf-8')
header,tail=(root/'work/rime-ice/rime_ice.dict.yaml').read_text(encoding='utf-8').split('...\n',1)
dictionary=yaml.load(header,Loader=yaml.CSafeLoader)
dictionary['name']='gray_ime'
dictionary['import_tables'].append('gray_user_words')
(destination/'gray_ime.dict.yaml').write_text('---\n'+yaml.safe_dump(dictionary,allow_unicode=True,sort_keys=False)+'...\n'+tail,encoding='utf-8')
variant = copy.deepcopy(base)
variant['schema']['schema_id'] = 'gray_wanxiang'
variant['schema']['name'] = 'Gray-IME · 万象语法'
variant['schema']['dependencies'].append('gray_readings')
variant['engine']['translators'].append('lua_translator@gray_prediction_translator')
variant['engine']['filters'].append('lua_filter@gray_prediction_filter')
variant['gray_prediction'] = {'reading_dictionary':'gray_readings'}
# 参数采用所选雾凇版本自带的万象接入配方。
recipe = yaml.safe_load((root/'work/rime-ice/others/recipes/grammar.recipe.yaml').read_text(encoding='utf-8'))
patch = next(iter(recipe['patch_files'].values()))[0]['patch/+']
variant['grammar'] = patch['grammar']
variant['translator']['contextual_suggestions'] = patch['translator/contextual_suggestions']
variant['translator']['max_homophones'] = patch['translator/max_homophones']
destination.mkdir(parents=True,exist_ok=True)
(destination/'gray_wanxiang.schema.yaml').write_text('# Generated from the pinned Rime Ice schema; model is an optional user download.\n'+yaml.safe_dump(variant,allow_unicode=True,sort_keys=False),encoding='utf-8')
