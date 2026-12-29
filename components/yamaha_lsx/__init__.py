import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import esp32, time
from esphome.const import CONF_ID, CONF_MAC_ADDRESS, CONF_TIME_ID

CODEOWNERS = ["@kleju00"]
MULTI_CONF = False

CONF_YAMAHA_LSX_ID = "yamaha_lsx_id"
CONF_SPP_CHANNEL = "spp_channel"
CONF_KEEP_BT_ALIVE = "keep_bt_alive"

yamaha_lsx_ns = cg.esphome_ns.namespace("yamaha_lsx")
YamahaLSXHub = yamaha_lsx_ns.class_("YamahaLSXHub", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(YamahaLSXHub),
        cv.Required(CONF_MAC_ADDRESS): cv.mac_address,
        cv.Optional(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
        cv.Optional(CONF_SPP_CHANNEL, default=1): cv.int_range(min=1, max=30),
        cv.Optional(CONF_KEEP_BT_ALIVE, default=True): cv.boolean,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    esp32.include_builtin_idf_component("bt")

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    mac = config[CONF_MAC_ADDRESS].parts
    cg.add(var.set_mac_address([mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]]))
    cg.add(var.set_spp_channel(config[CONF_SPP_CHANNEL]))
    cg.add(var.set_keep_bt_alive(config[CONF_KEEP_BT_ALIVE]))

    if CONF_TIME_ID in config:
        time_comp = await cg.get_variable(config[CONF_TIME_ID])
        cg.add(var.set_time(time_comp))
