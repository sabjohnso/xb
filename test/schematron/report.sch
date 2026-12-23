<schema xmlns="http://purl.oclc.org/dml/schematron">
  <pattern id="hold">
    <rule context="parcel">
      <report test="@state = 'held'">Parcel on hold.</report>
    </rule>
  </pattern>
</schema>
