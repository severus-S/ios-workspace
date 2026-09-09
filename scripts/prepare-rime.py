"""由固定的雾凇配置生成可选语法方案，不下载或捆绑语法模型。"""
import copy
from pathlib import Path
import sys
import yaml

root = Path(__file__).resolve().parent.parent
destination = Path(sys.argv[1])
base = yaml.load((root/'work/rime-ice/rime_ice.schema.yaml').read_text(encoding='utf-8'),Loader=yaml.CSafeLoader)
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
