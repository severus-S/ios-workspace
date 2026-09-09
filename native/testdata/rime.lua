-- 探针单独部署到自己的用户目录，不修改已安装输入法的配置。
package.path = rime_api.get_user_data_dir() .. "/?.lua;" .. package.path
local gray_module = dofile(rime_api.get_user_data_dir() .. "/gray_predict.lua")
gray_prediction_translator = gray_module.translator
gray_second_filter = gray_module.filter
