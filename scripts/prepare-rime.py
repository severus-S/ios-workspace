"""由固定雾凇配置生成方案并接入补充词库，不捆绑语法模型。"""
import copy
from pathlib import Path
import sys
import yaml
from lexicons import prepare_lexicons

root = Path(__file__).resolve().parent.parent
destination = Path(sys.argv[1])
base = yaml.load((root/'work/rime-ice/rime_ice.schema.yaml').read_text(encoding='utf-8'),Loader=yaml.CSafeLoader)
# 个人词汇是独立补充表，继续使用原有的 rime_ice 用户学习库。
base['translator']['dictionary'] = 'gray_ime'
base['translator']['user_dict'] = 'rime_ice'
base['schema']['dependencies'].append('gray_learning_internal')
base['engine']['translators'] = ['lua_translator@gray_learning_translator' if item == 'script_translator' else item for item in base['engine']['translators']]
base['engine']['translators'].insert(0,'table_translator@gray_user_phrases')
base['gray_user_phrases'] = {'dictionary':'','user_dict':'gray_user_phrases','db_class':'stabledb','enable_completion':False,'enable_sentence':False,'initial_quality':99}
destination.mkdir(parents=True,exist_ok=True)
prepare_lexicons(destination)
(destination/'rime_ice.schema.yaml').write_text(yaml.safe_dump(base,allow_unicode=True,sort_keys=False),encoding='utf-8')
header,tail=(root/'work/rime-ice/rime_ice.dict.yaml').read_text(encoding='utf-8').split('...\n',1)
dictionary=yaml.load(header,Loader=yaml.CSafeLoader)
dictionary['name']='gray_ime'
dictionary['import_tables'].append('gray_user_words')
# Rime 的 import_tables 读取直接词表，不递归展开词表里的 import_tables。
dictionary['import_tables'].extend(['gray_llm', 'moegirl', 'zhwiki'])
(destination/'gray_ime.dict.yaml').write_text('---\n'+yaml.safe_dump(dictionary,allow_unicode=True,sort_keys=False)+'...\n'+tail,encoding='utf-8')
# 保留已有英文词的权重，将 AI 英文补充挂到同一个英文翻译器。
english_header, english_tail = (root/'work/rime-ice/melt_eng.dict.yaml').read_text(encoding='utf-8').split('...\n', 1)
english = yaml.safe_load(english_header)
english['import_tables'].append('gray_llm_en')
(destination/'melt_eng.dict.yaml').write_text('---\n'+yaml.safe_dump(english,allow_unicode=True,sort_keys=False)+'...\n'+english_tail,encoding='utf-8')
variant = copy.deepcopy(base)
variant['schema']['schema_id'] = 'gray_wanxiang'
variant['schema']['name'] = 'Gray-IME · 万象语法'
variant['schema']['dependencies'].append('gray_readings')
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
